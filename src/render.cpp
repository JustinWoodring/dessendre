// render.cpp — the forward renderer. See render.h.
#include "render.h"
#include "gl_util.h"
#include <algorithm>
#include <chrono>
#include <cstring>

extern "C" float* nx_stbi_loadf(const char* p, int* x, int* y, int* c, int rq);

static inline constexpr int MAXL = 36;
static inline constexpr int MAXZ = 8;
static inline constexpr int CHUNK_VERTS = 1536;  // whole triangles

// ------------------------------------------------------------------ shaders
static const char* VS_SURF = R"(#version 300 es
layout(location=0) in vec3 aP; layout(location=1) in vec3 aN; layout(location=2) in vec2 aUV;
uniform mat4 uVP; uniform mat4 uM; uniform float uWind, uTime;
out vec3 vP; out vec3 vN; out vec2 vUV;
void main(){
  vec4 w = uM*vec4(aP,1.0);
  vec3 n = mat3(uM)*aN;
  if (uWind > 0.0){
    vec2 dir = vec2(.94, -.34);
    float gust = sin(dot(w.xz, vec2(.71,.36)) - uTime*2.1) * .63
               + sin(dot(w.xz, vec2(.28,-.64)) - uTime*1.15) * .37;
    float h = aUV.y;
    w.xz += dir * (gust * h*h * uWind);
    n.y -= dot(n.xz,dir) * gust * h * uWind * 5.0;
  }
  vP = w.xyz; vN = normalize(n); vUV = aUV; gl_Position = uVP*w;
})";

// The lighting every surface shares: baked light from the probe volume (static lamps, bounce, sky), the
// dynamic lights analytically with shadows, specular from every light, reflections from the probes indoors
// and from the environment outdoors, fog by zone, one encode for the HDR target.
static const char* FS_SURF_BODY = R"(
precision highp float; precision highp int; precision highp sampler2DShadow;
in vec3 vP; in vec3 vN; in vec2 vUV;
uniform sampler2D uBase; uniform sampler2D uNM; uniform sampler2D uARM;
uniform int uHasNM, uHasARM, uProj, uMode, uAlphaTest, uInlay, uAdditive;
uniform float uOpacity;
uniform vec3 uTint, uEmisColor, uInlayColor;
uniform float uScale, uEmis, uRough, uMetal, uSheen, uInlayRough;
uniform float uDetailFade;
uniform vec3 uEye;
uniform highp sampler2DArrayShadow uShadow; uniform int uShadowMask; uniform mat4 uLVP[4]; uniform vec4 uBiasC, uBiasS;
uniform vec4 uLP[36]; uniform vec4 uLC[36]; uniform vec4 uLS[36]; uniform int uLN; uniform int uNDyn;
uniform sampler2D uProbes; uniform vec2 uProbeTexel; uniform int uNZones;
uniform vec4 uZA[8]; uniform vec4 uZB[8]; uniform vec4 uZC[8]; uniform vec4 uZLo[8]; uniform vec4 uZHi[8];
uniform sampler2D uEnv; uniform vec3 uMoonDir; uniform float uSkyGain;
uniform vec3 uFogIn, uFogOut; uniform float uFogInK, uFogOutK, uEnc, uSpecGain, uProbeGain; uniform int uDebug;
uniform float uReflectionStrength; uniform mat4 uView;
uniform bool uTerrain;
uniform sampler2D uGrass, uRock, uGrassNormal, uRockNormal;
uniform vec3 uGrassTint, uRockTint;
uniform float uTime, uAurora;
layout(location=0) out vec4 frag;
layout(location=1) out vec4 reflector;
const float PI = 3.14159265; const float EMAX = 4.0;

vec2 project(){
  if (uProj == 0) return vUV * uScale;
  if (uProj == 2) return vP.xz * uScale;
  vec3 a = abs(vN);
  if (a.x > a.y && a.x > a.z) return vP.zy * uScale;
  return (a.y > a.z) ? vP.xz * uScale : vP.xy * uScale;
}
vec2 skyUv(vec3 d){ return vec2(atan(d.x, -d.z)/6.2831853 + 0.5, acos(clamp(d.y, -1.0, 1.0))/3.14159265); }
vec3 encode(vec3 c){ if (uEnc < 0.5) return c; return sqrt(min(c, vec3(EMAX))/EMAX); }
vec3 nrm(vec3 v){ return v / max(length(v), 1e-6); }                    // never a nan: a zero vector stays zero
vec3 fin(vec3 x){ return vec3(x.r >= 0.0 && x.r < 1e9 ? x.r : 0.0, x.g >= 0.0 && x.g < 1e9 ? x.g : 0.0, x.b >= 0.0 && x.b < 1e9 ? x.b : 0.0); }   // a nan or an infinity reads as zero
float skyHash(vec3 p){ p = fract(p*0.1031); p += dot(p, p.yzx + 33.33); return fract((p.x + p.y)*p.z); }
vec3 skyHash3(vec3 p){ p = fract(p*vec3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yxz + 33.33); return fract((p.xxy + p.yxx)*p.zyx); }
float skyNoise(vec3 p){ vec3 i = floor(p), f = fract(p); f = f*f*(3.0 - 2.0*f);
  return mix(mix(mix(skyHash(i), skyHash(i + vec3(1,0,0)), f.x), mix(skyHash(i + vec3(0,1,0)), skyHash(i + vec3(1,1,0)), f.x), f.y),
             mix(mix(skyHash(i + vec3(0,0,1)), skyHash(i + vec3(1,0,1)), f.x), mix(skyHash(i + vec3(0,1,1)), skyHash(i + vec3(1,1,1)), f.x), f.y), f.z); }
float skyFbm(vec3 p){ return skyNoise(p)*0.5333 + skyNoise(p*2.07 + 11.0)*0.2667 + skyNoise(p*4.3 + 23.0)*0.1333 + skyNoise(p*8.9 + 37.0)*0.0667; }
float starLayer(vec3 d, float cells, float density, float radius){       // one star per kept hash cell, a soft disc measured in 1 - dot(d, s)
  vec3 c = floor(d*cells); vec3 h = skyHash3(c); if (h.x > density) return 0.0;
  float q = 1.0 - dot(d, normalize(c + 0.2 + 0.6*h));
  return (1.0 - smoothstep(radius*.25, radius, q)) * (.25 + 1.6*pow(h.z, 5.0));
}
float shadowAt(vec3 P, vec3 N, float ndl, int slot){
  vec4 lc = uLVP[slot] * vec4(P + N*0.05, 1.0);                       // the sample sits a little off the surface
  if (lc.w <= 0.0) return 1.0;                                        // behind the light: outside its map, so unshadowed
  vec3 sc = lc.xyz/lc.w*0.5 + 0.5;
  if (sc.x < 0.003 || sc.x > 0.997 || sc.y < 0.003 || sc.y > 0.997 || sc.z > 1.0) return 1.0;
  float bias = uBiasC[slot] + uBiasS[slot]*(1.0 - ndl);
  vec2 ts = 1.6 / vec2(textureSize(uShadow,0).xy);
  float s = texture(uShadow, vec4(sc.xy, float(slot), sc.z - bias));        // the map is a 2D array: one layer per slot
  s += texture(uShadow, vec4(sc.xy + vec2( ts.x,  ts.y), float(slot), sc.z - bias));
  s += texture(uShadow, vec4(sc.xy + vec2(-ts.x,  ts.y), float(slot), sc.z - bias));
  s += texture(uShadow, vec4(sc.xy + vec2( ts.x, -ts.y), float(slot), sc.z - bias));
  s += texture(uShadow, vec4(sc.xy + vec2(-ts.x, -ts.y), float(slot), sc.z - bias));
  return s/5.0;
}
int zoneOf(vec3 p){ int z = 0; for (int k = 1; k < uNZones; k++) if (all(greaterThan(p, uZLo[k].xyz)) && all(lessThan(p, uZHi[k].xyz))) z = k; return z; }
vec4 probeFace(int z, int f, vec3 fc){
  float nz = uZB[z].z; float fz = clamp(fc.z, 0.0, nz - 1.001); float iz = floor(fz); float tz = fz - iz;
  vec2 uv0 = vec2(uZB[z].w + float(f)*uZB[z].x + fc.x + 0.5, uZC[z].x + iz*uZB[z].y + fc.y + 0.5) * uProbeTexel;
  vec2 uv1 = uv0 + vec2(0.0, uZB[z].y * uProbeTexel.y);
  vec4 s0 = textureLod(uProbes, uv0, 0.0), s1 = textureLod(uProbes, uv1, 0.0);
  float v0 = step(0.01, s0.a), v1 = step(0.01, s1.a);
  float w = tz * v1 / max(v0*(1.0 - tz) + v1*tz, 1e-4);
  return mix(s0, s1, w);
}
// the light arriving from a direction's side of the sky: three faces weighted by the direction's squares
vec4 probeDir(int z, vec3 d, vec3 fc){
  float wx = d.x*d.x, wy = d.y*d.y, wz = d.z*d.z;
  vec4 s = vec4(0.0);
  float ws = 1e-5;
  if (wx > 1e-4){ s += probeFace(z, d.x >= 0.0 ? 0 : 1, fc) * wx; ws += wx; }
  if (wy > 1e-4){ s += probeFace(z, d.y >= 0.0 ? 2 : 3, fc) * wy; ws += wy; }
  if (wz > 1e-4){ s += probeFace(z, d.z >= 0.0 ? 4 : 5, fc) * wz; ws += wz; }
  s /= ws;
  return vec4(s.rgb, clamp((s.a - 0.5) * 2.0, 0.0, 1.0));
}
// Curving sheets, thin vertical rays and a warm hem.
vec3 aurora(vec3 d, float t){
  if (d.z < .06 || d.y < .06 || d.y > .63) return vec3(0.0);
  float x = atan(d.x, d.z);
  vec3 glow = vec3(0.0);
  for (int i=0; i<2; ++i){
    float k = float(i), a = x + .22*k + .035*sin(t*.11 + x*2.8);
    float line = .27 + .105*k + .073*sin(a*3.8-1.3*k) + .029*sin(a*9.0 + k*2.0) + .015*cos(a*17.0);
    float f = d.y - line;
    float ray = .59 + .23*sin(a*83.0 + 3.0*sin(a*13.0) - t*.22) + .18*sin(a*151.0 + t*.36);
    float curtain = smoothstep(-.018,.028,f) * (1.0-smoothstep(.052,.21+.03*sin(a*20.0), f)) * ray;
    float hem = exp(-abs(f)*103.0) * (.36+.64*ray);
    vec3 jade = vec3(.071,.45,.34), gold = vec3(1.0,.62,.16);
    glow += mix(jade, gold, .14+.53*pow(.5+.5*sin(4.4*a+1.2*k),2.0))*curtain*.31;
    glow += mix(jade, gold, .68+.25*cos(a*8.0))*hem*.12;
  }
  return glow*(1.0-smoothstep(.60,1.48,abs(x)));
}
void main(){
  reflector = vec4(0.0);
  if (uDebug == 6){ frag = vec4(1.0, 0.0, 0.0, 1.0); return; }      // debug: every fragment red
  if (uDebug == 7){ frag = vec4(0.0, 1.0, 0.0, 1.0); return; }      // debug: after the alpha test
  if (uMode == 5){                                                   // the sky, by direction
    vec3 d = normalize(vP - uEye);
    float up = d.y;
    vec3 c = mix(vec3(0.030, 0.034, 0.052), vec3(0.006, 0.008, 0.021), pow(clamp(up, 0.0, 1.0), 0.42));   // a pale cool horizon into a deep navy
    float m = dot(d, uMoonDir);
    if (up < 0.0){                                                        // below the horizon: a sea of cloud, projected onto a plane far beneath the cliff
      vec2 sp = d.xz / max(-up, 0.02) * 0.6; float sl = skyFbm(vec3(sp*0.5, 5.0));
      float sea = smoothstep(0.36, 0.72, sl);
      vec3 seaCol = mix(vec3(0.026, 0.030, 0.046), vec3(0.075, 0.082, 0.105) + vec3(0.05, 0.06, 0.08)*pow(max(m, 0.0), 4.0), sea);
      c = mix(seaCol, vec3(0.036, 0.040, 0.056), smoothstep(-0.14, 0.0, up));
    }
    vec3 mwN = normalize(vec3(0.45, 0.75, 0.5)); float band = dot(d, mwN);  // the river of dust along a tilted great circle
    float dust = skyFbm(d*5.0 + 3.0);
    c += vec3(0.040, 0.044, 0.064) * exp(-band*band*18.0) * (0.35 + 0.9*dust) * smoothstep(-0.05, 0.2, up);
    float st = starLayer(d, 70.0, 0.04, 2.0e-6) + starLayer(d, 130.0, 0.045, 0.9e-6) + starLayer(d, 220.0, 0.05, 0.4e-6)*0.5;
    c += vec3(0.80, 0.88, 1.0) * st * (0.6 + 0.8*exp(-band*band*10.0)) * smoothstep(0.02, 0.2, up) * (1.0 - 0.8*smoothstep(0.5, 0.8, dust));
    vec2 cp = d.xz / max(d.y, 0.06); float cl = skyFbm(vec3(cp*0.42 + 7.0, 2.0));   // cloud masses seen from below, lit on their moon side
    float cm = smoothstep(0.50, 0.80, cl) * smoothstep(0.0, 0.3, d.y);
    c = mix(c, vec3(0.010, 0.012, 0.020) + vec3(0.070, 0.080, 0.105) * pow(max(m, 0.0), 6.0) * (0.4 + 0.6*cl), cm*0.9);
    if (uAurora > 0.0) c += aurora(d,uTime)*uAurora*(1.0-.42*cm);
    c += vec3(1.0,0.96,0.88) * (smoothstep(0.99975, 0.9999, m) * 6.0 + pow(max(m,0.0), 400.0)*0.5 + pow(max(m,0.0), 16.0)*0.04);   // the moon, its halo, its wide light
    frag = vec4(encode(c), 1.0); return;
  }
#ifdef ALLOW_DISCARD
  // Complementary ordered coverage. Discard only after shading derivatives have been evaluated.
  bool hideDetail = false;
  if (uDetailFade != 1.0){
    ivec2 p = ivec2(gl_FragCoord.xy);
    int a = (((p.x ^ p.y) & 1) << 1) | (p.y & 1);
    int b = ((p.x ^ p.y) & 2) | ((p.y >> 1) & 1);
    float threshold = (float(4*a + b) + .5) / 16.0;
    hideDetail = uDetailFade > 0.0 ? threshold >= uDetailFade : threshold < -uDetailFade;
  }
#endif
  vec2 uv = project();
  vec4 tx = texture(uBase, uv);
  vec3 alb = tx.rgb * uTint; float alpha = tx.a;
  vec3 blendWeight = vec3(1,0,0);
  vec2 ux = vec2(0), uy = vec2(0);
  if (uTerrain){
    ux = dFdx(uv); uy = dFdy(uv);
    float rock = clamp(vUV.y,0.0,1.0), cover = clamp(vUV.x,0.0,1.0);
    cover = clamp(cover + (dot(tx.rgb,vec3(.31,.41,.28))-.175)*2.0*cover*(1.0-cover),0.0,1.0);
    float grass = cover*(1.0-rock);
    blendWeight = vec3(1.0-grass-rock,grass,rock);
    alb *= blendWeight.x;
    if (grass > .002) alb += textureGrad(uGrass,uv,ux,uy).rgb*uGrassTint*grass;
    if (rock > .002) alb += textureGrad(uRock,uv,ux,uy).rgb*uRockTint*rock;
  }
#ifdef ALLOW_DISCARD
  if (uDebug == 9){ if (hideDetail) discard; frag = vec4(vec3(alpha), 1.0); return; }
  if (uAlphaTest == 1 && alpha < 0.5) discard;
  if (uDebug == 8){ if (hideDetail) discard; frag = vec4(alb, 1.0); return; }
  if (uMode == 1){                                                   // unlit: sprites, backdrops
    if (hideDetail) discard;
    vec3 u = alb * uEmis * uEmisColor;
    if (uAdditive == 1){ frag = vec4(encode(u * alpha), 1.0); return; }  // premultiplied: the blend adds it to what is behind
    frag = vec4(encode(u), alpha); return; }
#else
  if (uMode == 1){                                                   // unlit: sprites, backdrops
    vec3 u = alb * uEmis * uEmisColor;
    if (uAdditive == 1){ frag = vec4(encode(u * alpha), 1.0); return; }
    frag = vec4(encode(u), alpha); return; }
#endif
  vec3 N = nrm(vN), V = nrm(uEye - vP);
  if (dot(N, V) < 0.0) N = -N;
  float variance = 0.0;
  if (uHasNM == 1){
    vec3 nm = texture(uNM, uv).xyz;
    if (uTerrain){
      nm *= blendWeight.x;
      if (blendWeight.y > .002) nm += textureGrad(uGrassNormal,uv,ux,uy).xyz*blendWeight.y;
      if (blendWeight.z > .002) nm += textureGrad(uRockNormal,uv,ux,uy).xyz*blendWeight.z;
    }
    vec3 unpacked = nm*2.0-1.0;
    variance = max(0.0,1.0-dot(unpacked,unpacked))*.052;
    nm = mix(vec3(0.0,0.0,1.0),unpacked,.55);
    vec3 dp1 = dFdx(vP), dp2 = dFdy(vP); vec2 duv1 = dFdx(uv), duv2 = dFdy(uv);
    vec3 dp2p = cross(dp2, N), dp1p = cross(N, dp1);
    vec3 T = dp2p*duv1.x + dp1p*duv2.x, B = dp2p*duv1.y + dp1p*duv2.y;
    float fm = max(dot(T,T), dot(B,B)); float k = fm > 0.0 ? inversesqrt(fm) : 0.0;   // the longer of the two axes becomes unit length
    vec3 mapped = nrm(T*(nm.x*k) + B*(nm.y*k) + N*nm.z);
    if (dot(mapped,mapped) > .5) N = mapped;
  }
  float rough = uRough, metal = uMetal;
  vec4 arm = uHasARM == 1 ? texture(uARM, uv) : vec4(1.0, 0.75, 0.0, 0.0);
  if (rough < 0.0) rough = arm.g; if (metal < 0.0) metal = arm.b;
  if (uInlay == 1){ float s = arm.a; alb = mix(alb, uInlayColor, s); metal = mix(metal, 1.0, s); rough = mix(rough, uInlayRough, s); }
  // Broaden subpixel highlights so distant normal-mapped surfaces don't sparkle.
  vec3 nx = dFdx(N), ny = dFdy(N);
  variance += min(.24*(dot(nx,nx)+dot(ny,ny)),.16);
#ifdef ALLOW_DISCARD
  if (hideDetail) discard;
#endif
  int zone = zoneOf(vP + N*0.1);
  vec3 fc = clamp((vP - uZA[zone].xyz) / uZA[zone].w - 0.5, vec3(0.0), uZB[zone].xyz - 1.001);
  vec4 pr = probeDir(zone, N, fc);
  vec3 E = fin(pr.rgb * pr.rgb * EMAX * uProbeGain);
  float ao = pr.a;
  vec3 F0 = mix(vec3(0.04), alb, metal), kd = alb * (1.0 - metal);
  vec3 spec = vec3(0.0);
  float ndv = clamp(dot(N, V), 0.0, 1.0);
  float a = max(rough*rough,.0025), a2 = min(1.0,a*a+variance);
  rough = sqrt(sqrt(a2));
  if (uReflectionStrength > 0.0){
    vec3 face = dot(vN,V) < 0.0 ? -vN : vN;
    vec3 viewN = mat3(uView)*nrm(mix(face,N,.18));
    float strength = uReflectionStrength*(1.0-smoothstep(.16,.52,rough))*mix(.38,1.0,(1.0-ndv)*(1.0-ndv));
    reflector = vec4(viewN*.5+.5,strength);
  }
  float gvBase = sqrt(ndv*ndv*(1.0-a2) + a2);
  for (int i = 0; i < uLN; i++){
    float radius = uLP[i].w;
    vec3 Ld; float q2 = 0.0;
    if (radius < 0.0) Ld = uLS[i].xyz;
    else {
      Ld = uLP[i].xyz - vP; float d2 = dot(Ld, Ld), limit = radius*2.5;
      if (d2 > limit*limit) continue;
      Ld *= inversesqrt(max(d2, 1e-8));
      q2 = d2 / max(radius*radius, 1e-6);
    }
    float ndl = dot(N, Ld); if (ndl <= 0.0) continue;
    int slot = int(uLS[i].w);                                          // -1 means unshadowed, not slot zero
    float sh = slot >= 0 && slot < 4 && (uShadowMask & (1 << slot)) != 0 ? shadowAt(vP, N, ndl, slot) : 1.0;
    if (sh <= 0.0) continue;
    float q4 = q2*q2;
    float att = radius < 0.0 ? 1.0 : 1.0 / ((1.0 + q4)*(1.0 + q4));
    vec3 Li = uLC[i].rgb * uLC[i].a * att;
    if (i < uNDyn) E += Li * ndl * sh / PI;
    vec3 H = nrm(Ld + V); float ndh = max(dot(N, H), 0.0), vdh = clamp(dot(V, H), 0.0, 1.0);
    float dd = ndh*ndh*(a2 - 1.0) + 1.0; float D = a2/(PI*dd*dd);
    float gv = ndl*gvBase, gl = ndv*sqrt(ndl*ndl*(1.0-a2) + a2); float Gs = 0.5/max(gv + gl, 1e-5);
    float u = 1.0 - vdh, u2 = u*u;
    vec3 F = F0 + (1.0 - F0)*(u2*u2*u);
    spec += D * Gs * F * ndl * sh * Li;
  }
  vec3 col = kd * E * mix(1.0, ao, 0.9) + fin(spec) * uSpecGain;
  float ndvInv = 1.0 - ndv, ndvInv2 = ndvInv*ndvInv;
  float fres = ndvInv2*ndvInv2*ndvInv;
  vec3 kEnv = F0 * (1.0 - rough*0.75) + vec3(0.04)*fres*(1.0 - rough);
  vec3 env = vec3(0.0);
  if (uMode == 2 || max(kEnv.r, max(kEnv.g, kEnv.b)) > 0.001){
    vec3 R = reflect(-V, N);
    if (zone == 0) env = textureLod(uEnv, skyUv(R), rough*6.0).rgb * uSkyGain;
    else { vec3 prR = probeDir(zone, R, fc).rgb; env = prR*prR*EMAX*uProbeGain; }
    env = fin(env);
  }
  col += env * kEnv * (0.4 + 0.6*ao) * 0.5;                            // the room in the gold: present, never glaring
  if (uSheen > 0.0) col += uTint * uSheen * (ndvInv2*ndvInv) * (E*0.6 + vec3(0.015));
  col += alb * uEmis * uEmisColor;
  if (uDebug == 11){ frag = vec4(clamp(E*4.0, 0.0, 1.0), 1.0); return; }             // debug: the baked irradiance
  if (uDebug == 12){ frag = vec4(abs(N), 1.0); return; }                         // debug: the shaded normal
  if (uDebug == 13){ frag = vec4(pr.a, pr.a, pr.a, 1.0); return; }               // debug: the baked occlusion
  if (uDebug == 10){ frag = vec4((any(isnan(vP)) || any(isinf(vP))) ? 1.0 : 0.0, (any(isnan(N)) || any(isinf(N))) ? 1.0 : 0.0, (any(isnan(E)) || any(isinf(E))) ? 1.0 : 0.0, 1.0); return; }   // debug: red = bad position, green = bad normal, blue = bad irradiance
  if (uMode == 2){                                                   // glass: a reflection over a faint tint
    vec3 g = env * (0.025 + fres*0.12) + alb*0.025 + spec*0.24;
    frag = vec4(encode(g), clamp(0.018 + uOpacity*0.12 + fres*0.48, 0.0, 0.72)); return;
  }
  float dist = length(uEye - vP); float k = zone == 0 ? uFogOutK : uFogInK; float f = 1.0 - exp(-dist*dist*k*k);
  col = mix(col, zone == 0 ? uFogOut : uFogIn, f);
  frag = vec4(encode(col), alpha);
})";

static const char* VS_DEPTH = R"(#version 300 es
layout(location=0) in vec3 aP; uniform mat4 uLVP; uniform mat4 uM;
void main(){ gl_Position = uLVP*uM*vec4(aP,1.0); })";
static const char* FS_DEPTH = R"(#version 300 es
void main(){} )";

static const char* VS_POST = R"(#version 300 es
void main(){ vec2 p = vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); gl_Position = vec4(p*2.0-1.0, 0.0, 1.0); })";

// volumetric light: from each pixel, march toward the light through the depth buffer
static const char* FS_SHAFT = R"(#version 300 es
precision highp float;
uniform sampler2D uD; uniform vec2 uRes;
uniform vec4 uL[4]; uniform vec3 uLC[4]; uniform float uGain;
out vec4 frag;
void main(){
  vec2 uv = gl_FragCoord.xy/uRes; vec3 acc = vec3(0.0);
  const float decayRate = 0.91;
  const int STEPS = 20;
  const float normWeight = (1.0 - decayRate) / (1.0 - pow(decayRate, float(STEPS)));
  for (int i = 0; i < 4; i++){
    if (uL[i].w < 0.5) continue;
    float z = uL[i].z - 0.0015;
    // If the light is behind opaque geometry, it contributes nothing anywhere.
    if (all(greaterThanEqual(uL[i].xy, vec2(0.0))) && all(lessThanEqual(uL[i].xy, vec2(1.0))) &&
        textureLod(uD, uL[i].xy, 0.0).x < z) continue;
    vec2 d = uL[i].xy - uv, stp = d / float(STEPS), p = uv; float decay = 1.0, sum = 0.0;
    for (int k = 0; k < STEPS; k++){ p += stp; sum += step(z, textureLod(uD, p, 0.0).x)*decay; decay *= decayRate; }
    acc += uLC[i] * uGain * sum * normWeight / (1.0 + dot(d, d)*16.0);
  }
  frag = vec4(acc, 1.0); })";

// screen-space occlusion from the depth buffer, in world units
static const char* FS_SSAO = R"(#version 300 es
precision highp float;
uniform sampler2D uD; uniform vec2 uRes; uniform mat4 uProj; uniform float uRadius;
out vec4 frag;
float h21(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
// This perspective projection has clip.w = -view.z; undo just the depth mapping for the taps.
float viewZ(float d){ return -uProj[3][2] / (d*2.0 - 1.0 + uProj[2][2]); }
void main(){
  vec2 uv = gl_FragCoord.xy/uRes; float d0 = texture(uD, uv).x;
  float z0 = viewZ(d0);
  vec3 P = vec3((uv*2.0 - 1.0) * (-z0 / vec2(uProj[0][0], uProj[1][1])), z0);
  vec3 N = normalize(cross(dFdx(P), dFdy(P)));
  // Evaluate derivatives before depth can split a fragment quad at a silhouette.
  if (d0 > 0.9999){ frag = vec4(1.0); return; }
  float ang = h21(gl_FragCoord.xy) * 6.2831853;
  vec3 T = normalize(abs(N.z) < 0.9 ? cross(N, vec3(0,0,1)) : cross(N, vec3(1,0,0))); vec3 B = cross(N, T);
  vec2 dir = vec2(cos(ang),sin(ang));
  const mat2 rotate = mat2(-.7373688,.6754903,-.6754903,-.7373688);
  float occ = 0.0; const int NS = 8;
  for (int i = 0; i < NS; i++){
    float r = uRadius * (0.3 + 0.7*float(i)/float(NS));
    vec3 s = P + (T*dir.x + B*dir.y + N*.7)*r*.6;
    dir = rotate*dir;
    vec2 suv = s.xy*vec2(uProj[0][0],uProj[1][1])/-s.z*.5+.5;
    if (any(lessThan(suv, vec2(0.0))) || any(greaterThan(suv, vec2(1.0)))) continue;
    float qz = viewZ(texture(uD, suv).x);
    if (qz > s.z + 0.02 && P.z - qz < uRadius*2.0) occ += 1.0;      // a nearer surface shadows the sample
  }
  frag = vec4(clamp(1.0 - occ/float(NS) * 1.0, 0.0, 1.0)); })";

static const char* FS_AOBLUR = R"(#version 300 es
precision highp float; uniform sampler2D uT; uniform sampler2D uD; uniform vec2 uRes; uniform vec2 uDir;
out vec4 frag;
void main(){
  vec2 uv = gl_FragCoord.xy/uRes; float d0 = texture(uD, uv).x; float s = 0.0, w = 0.0;
  for (int i = -3; i <= 3; i++){ vec2 o = uv + uDir*float(i)/uRes; float d = texture(uD, o).x; float wgt = exp(-float(i*i)*0.15) * (abs(d - d0) < 0.002 ? 1.0 : 0.1); s += texture(uT, o).r*wgt; w += wgt; }
  frag = vec4(s/max(w, 1e-4)); })";

static const char* FS_BRIGHT = R"(#version 300 es
precision highp float; uniform sampler2D uT; uniform vec2 uRes; uniform float uEnc; out vec4 frag;
void main(){ vec2 uv = gl_FragCoord.xy/uRes; vec3 c = texture(uT, uv).rgb; if (uEnc > 0.5) c = c*c*4.0; float l = dot(c, vec3(0.299,0.587,0.114));
  frag = vec4(c*smoothstep(0.6, 1.2, l), 1.0); })";
static const char* FS_BLUR = R"(#version 300 es
precision highp float; uniform sampler2D uT; uniform vec2 uRes; uniform vec2 uDir; out vec4 frag;
void main(){ vec2 uv = gl_FragCoord.xy/uRes; vec3 s = texture(uT, uv).rgb*0.227;
  s += texture(uT, uv + uDir*1.384).rgb*0.316; s += texture(uT, uv - uDir*1.384).rgb*0.316;
  s += texture(uT, uv + uDir*3.230).rgb*0.070; s += texture(uT, uv - uDir*3.230).rgb*0.070; frag = vec4(s, 1.0); })";

// Trace the camera depth at half resolution. Misses leave the existing probe/environment reflection intact.
static const char* FS_REFLECTION = R"(#version 300 es
precision highp float;
uniform sampler2D uScene, uDepth, uMask;
uniform vec2 uRes, uProj, uPlanes;
uniform float uEnc;
out vec4 frag;
float eyeDepth(float d){ return uPlanes.x / (uPlanes.y - d); }
vec2 project(vec3 p){ return p.xy*uProj/(-p.z)*.5+.5; }
void main(){
  frag = vec4(0.0);
  vec2 uv = gl_FragCoord.xy/uRes;
  vec4 mask = texture(uMask,uv);
  if (mask.a <= 0.0) return;
  float depth = eyeDepth(texture(uDepth,uv).r);
  if (depth > 28.0) return;
  vec3 n = normalize(mask.rgb*2.0-1.0);
  vec3 p = vec3((2.0*uv-1.0)*depth/uProj,-depth);
  vec3 ray = reflect(normalize(p),n);
  vec3 origin = p+n*.045;
  float before = 0.0;
  bool inFront = true;
  for (int i=1; i<=23; ++i){
    float f = float(i), t = .058*f+.017*f*f;
    vec3 q = origin+ray*t;
    if (-q.z <= .055) break;
    vec2 at = project(q);
    if (any(lessThanEqual(at,vec2(0.0))) || any(greaterThanEqual(at,vec2(1.0)))) break;
    if (length((at-uv)*uRes) < 1.1) continue;
    float d = texture(uDepth,at).r;
    float behind = -q.z-eyeDepth(d);
    if (d < 1.0 && behind >= 0.0 && inFront){
      float lo = before, hi = t;
      for (int j=0; j<5; ++j){
        float mid = (lo+hi)*.5;
        vec3 b = origin+ray*mid;
        if (-b.z >= eyeDepth(texture(uDepth,project(b)).r)) hi = mid; else lo = mid;
      }
      vec3 h = origin+ray*hi;
      vec2 hit = project(h);
      float front = eyeDepth(texture(uDepth,hit).r);
      float gap = -h.z-front, tolerance = .052+.019*front;
      if (gap >= 0.0 && gap < tolerance && length((hit-uv)*uRes) >= 1.1){
        vec2 edge = min(hit,1.0-hit);
        float fade = smoothstep(0.0,.085,min(edge.x,edge.y))*(1.0-smoothstep(4.0,10.3,hi))
                     *(1.0-smoothstep(tolerance*.45,tolerance,gap))*(1.0-smoothstep(16.0,28.0,depth));
        vec3 sampleColor = texture(uScene,hit).rgb;
        if (uEnc > .5) sampleColor = sampleColor*sampleColor*4.0;
        frag = vec4(sampleColor*fade,1.0);
      }
      return;
    }
    before = t;
    inFront = d >= 1.0 || behind < 0.0;
  }
})";

// the composite: occlusion, shafts, bloom, the brush on the far field, one tonemap, the grade
static const char* FS_POST = R"(#version 300 es
precision highp float;
uniform sampler2D uC; uniform sampler2D uD; uniform sampler2D uB; uniform sampler2D uV; uniform sampler2D uAO;
uniform sampler2D uMask, uReflection; uniform bool uReflections;
uniform vec2 uRes; uniform float uTime, uExposure, uBloom, uKuwahara, uGrain, uZN, uZF, uEnc, uAOStrength, uShafts; uniform int uDebug;
out vec4 frag;
float lum(vec3 c){ return dot(c, vec3(0.299,0.587,0.114)); }
float h21(vec2 p){ p = fract(p*vec2(123.34,456.21)); p += dot(p,p+45.32); return fract(p.x*p.y); }
float linD(vec2 uv){ float d = texture(uD, uv).x; float n = uZN, f = uZF; float z = d*2.0-1.0; return (2.0*n*f)/(f+n - z*(f-n)); }
vec3 dec(vec3 c){ return uEnc > 0.5 ? c*c*4.0 : c; }
vec3 aces(vec3 c){ return clamp((c*(2.51*c + 0.03))/(c*(2.43*c + 0.59) + 0.14), 0.0, 1.0); }
void main(){
  vec2 uv = gl_FragCoord.xy/uRes; vec2 px = 1.0/uRes;
  vec3 hdr = dec(texture(uC, uv).rgb);
  float ao = (uAOStrength > .001 || uDebug == 3 || uDebug == 16 || uDebug == 18) ? texture(uAO,uv).r : 1.0;
  if (uDebug == 1){ frag = vec4(pow(clamp(hdr, 0.0, 1.0), vec3(1.0/2.2)), 1.0); return; }      // the scene target, raw
  if (uDebug == 2){ frag = vec4(vec3(linD(uv)/40.0), 1.0); return; }                            // linear depth to 40 m
  if (uDebug == 3){ frag = vec4(vec3(ao), 1.0); return; }                                       // occlusion
  if (uDebug == 4){ frag = vec4(texture(uV, uv).rgb*4.0, 1.0); return; }                          // the shafts
  if (uDebug == 5){ frag = vec4(texture(uB, uv).rgb*4.0, 1.0); return; }                          // the bloom
  if (uDebug == 16){ frag = vec4(vec3(mix(1.0, ao, uAOStrength)), 1.0); return; }                // the occlusion factor, as applied
  if (uDebug == 17){ frag = vec4(texture(uV, uv).rgb * uShafts + texture(uB, uv).rgb * uBloom, 1.0); return; }   // the additive term
  if (uDebug == 18){ frag = vec4(ao > 1.0 ? vec3(1.0, 0.0, 1.0) : (ao < 0.0 ? vec3(0.0, 1.0, 1.0) : vec3(ao)), 1.0); return; }
  vec3 reflection = vec3(0.0);
  if (uReflections){
    float weight = texture(uMask,uv).a;
    if (weight > 0.0) reflection = texture(uReflection,uv).rgb*weight;
  }
  if (uDebug == 19){ frag = vec4(pow(clamp(reflection*3.0,0.0,1.0),vec3(1.0/2.2)),1.0); return; }
  vec3 add = vec3(0.0);
  if (uShafts > .001) add += texture(uV,uv).rgb*uShafts;
  if (uBloom > .001) add += texture(uB,uv).rgb*uBloom;
  if (uKuwahara > .001){
    float depth = linD(uv);
    float kw = smoothstep(5.0,13.0,depth)*(1.0-smoothstep(130.0,280.0,depth))*uKuwahara;
    if (kw > .001){
      // Four overlapping 2×2 quadrants of one 3×3 footprint; axis taps are shared.
      vec2 d = px*2.0;
      vec3 x0=dec(texture(uC,uv-vec2(d.x,0)).rgb), x1=dec(texture(uC,uv+vec2(d.x,0)).rgb);
      vec3 y0=dec(texture(uC,uv-vec2(0,d.y)).rgb), y1=dec(texture(uC,uv+vec2(0,d.y)).rgb);
      vec3 mean=hdr;
      float best=1e20;
      for (int q=0; q<4; ++q){
        bool xp=(q&1)!=0,yp=(q&2)!=0;
        vec3 x=xp?x1:x0,y=yp?y1:y0;
        vec3 corner=dec(texture(uC,uv+vec2(xp?d.x:-d.x,yp?d.y:-d.y)).rgb);
        vec3 m=(hdr+x+y+corner)*.25;
        float variance=lum((hdr*hdr+x*x+y*y+corner*corner)*.25-m*m);
        if (variance<best){ best=variance; mean=m; }
      }
      hdr=mix(hdr,mean,kw);
    }
  }
  hdr = hdr * mix(1.0, ao, uAOStrength) + add + reflection;
  vec3 c = aces(hdr * uExposure);
  float l = lum(c);
  c = mix(vec3(l), c, 0.94);
  c += (l < 0.5) ? vec3(0.010, 0.008, 0.026)*(0.5-l)*0.9 : vec3(0.030, 0.020, 0.000)*(l-0.5)*0.7;
  vec2 q2 = (uv-0.5)*vec2(uRes.x/uRes.y*0.85, 1.15);
  c *= mix(1.0,.62,smoothstep(.35,1.25,length(q2)));
  c = pow(clamp(c, 0.0, 1.0), vec3(1.0/2.2));
  c += (h21(uv*uRes + fract(uTime)*371.0) - 0.5) * uGrain;                 // the grain is laid on the print, not on the negative
  frag = vec4(c, 1.0); })";

// ------------------------------------------------------------------ helpers
void Renderer::Bounds::add(V3 p){
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
}

Renderer::Frustum::Frustum(const M4& vp){
    // GL clip space is -w..w. Each inward-facing plane is row 3 +/- one other row.
    const float* m = vp.m;
    for (int i = 0; i < 6; ++i){
        int row = i / 2; float s = (i & 1) ? -1.f : 1.f;
        V3 n{m[3] + s*m[row], m[7] + s*m[4 + row], m[11] + s*m[8 + row]};
        float invLength = 1.f / len(n);
        planes[i] = {n*invLength, (m[15] + s*m[12 + row])*invLength};
    }
}

bool Renderer::Frustum::intersects(const Bounds& b) const {
    for (const Plane& p : planes){
        V3 corner{p.n.x >= 0.f ? b.hi.x : b.lo.x,
                  p.n.y >= 0.f ? b.hi.y : b.lo.y,
                  p.n.z >= 0.f ? b.hi.z : b.lo.z};
        if (dot(p.n, corner) + p.d < -0.001f) return false;
    }
    return true;
}

bool Renderer::Frustum::intersects(V3 center, float radius) const {
    for (const Plane& p : planes) if (dot(p.n, center) + p.d < -radius - 0.001f) return false;
    return true;
}

static inline uint16_t f16(float v){
    uint32_t x; std::memcpy(&x, &v, 4); uint16_t sign = (uint16_t)((x >> 16) & 0x8000), e8 = (uint16_t)((x >> 23) & 0xFF), man = (uint16_t)(x & 0x7FFFFF);
    if (e8 == 0) return sign; if (e8 >= 255) return (uint16_t)(sign | 0x7C00);
    int e = (int)e8 - 127 + 15; if (e >= 31) return (uint16_t)(sign | 0x7C00);
    if (e <= 0){ if (e < -10) return sign; uint32_t mm = man | 0x800000u; int sh = 14 - e; return (uint16_t)(sign | (mm >> sh)); }
    return (uint16_t)(sign | ((uint16_t)e << 10) | (uint16_t)(man >> 13));
}

Renderer::~Renderer(){
    for (auto& b : m_static) meshFree(b.buf);
    meshFree(m_detailBuffer);
    for (auto& t : m_texCache) glDeleteTextures(1, &t.second);
    if (m_env) glDeleteTextures(1, &m_env); if (m_probeTex) glDeleteTextures(1, &m_probeTex);
    for (GLuint* t : {&m_flatWhite, &m_flatNM, &m_flatARM, &m_flatGrey, &m_flatBlack}) if (*t) glDeleteTextures(1, t);
    for (GLuint p : {m_surfOpaque.id, m_surfAlpha.id, pDepth, pShaft, pSsao, pAoBlur, pBright, pBlur, pPost}) if (p) glDeleteProgram(p);
    if (pReflection) glDeleteProgram(pReflection);
    if (m_fboReflection) glDeleteFramebuffers(1, &m_fboReflection);
    if (m_texReflection) glDeleteTextures(1, &m_texReflection);
    if (m_texReflector) glDeleteTextures(1, &m_texReflector);
    glDeleteFramebuffers(4, m_shadowFbo);
    if (m_shadowTex) glDeleteTextures(1, &m_shadowTex);
    for (auto& cache : m_shadowCache){
        if (cache.fbo) glDeleteFramebuffers(1,&cache.fbo);
        if (cache.depth) glDeleteRenderbuffers(1,&cache.depth);
    }
}

GLuint Renderer::flat(GLuint& slot, float r, float g, float b, float a){
    if (!slot) slot = texFlat(r, g, b, a);
    return slot;
}

GLuint Renderer::texFor(const CpuTex& t, const std::string& key, bool srgb){
    std::string k = key + (srgb ? ":s" : ":l");
    auto it = m_texCache.find(k);
    if (it != m_texCache.end()) return it->second;
    GLuint tex = texUpload(t,srgb,m_aniso);
    m_texCache[k] = tex;
    return tex;
}

bool Renderer::initSurfProg(SurfProg& sp, bool allowDiscard){
    std::string fs = allowDiscard ? "#version 300 es\n#define ALLOW_DISCARD 1\n" : "#version 300 es\n";
    fs += FS_SURF_BODY;
    sp.id = gl_program(VS_SURF, fs.c_str());
    if (!sp.id) return false;
    auto L = [&](const char* n){ return glGetUniformLocation(sp.id, n); };
    auto& u = sp.U;
    u.vp = L("uVP"); u.m = L("uM"); u.base = L("uBase"); u.nm = L("uNM"); u.arm = L("uARM");
    u.wind = {L("uWind")}; u.time = L("uTime");
    sp.uDetailFade = L("uDetailFade");
    sp.UR = {L("uReflectionStrength"), L("uView")};
    u.hasnm = {L("uHasNM")}; u.hasarm = {L("uHasARM")}; u.tint = {L("uTint")};
    u.scale = {L("uScale")}; u.proj = {L("uProj")}; u.mode = {L("uMode")};
    u.opacity = {L("uOpacity")};
    u.emis = {L("uEmis")}; u.emisColor = {L("uEmisColor")};
    u.rough = {L("uRough")}; u.metal = {L("uMetal")}; u.sheen = {L("uSheen")};
    u.inlay = {L("uInlay")}; u.additive = {L("uAdditive")}; u.inlayColor = {L("uInlayColor")};
    u.inlayRough = {L("uInlayRough")}; u.alphaTest = {L("uAlphaTest")};
    u.eye = L("uEye"); u.shadow = L("uShadow"); u.lvp = L("uLVP"); u.biasC = L("uBiasC"); u.biasS = L("uBiasS");
    u.lp = L("uLP"); u.lc = L("uLC"); u.ls = L("uLS"); u.shadowMask = L("uShadowMask");
    u.ln = L("uLN"); u.ndyn = L("uNDyn"); u.probes = L("uProbes"); u.probeTexel = L("uProbeTexel"); u.nzones = L("uNZones");
    u.za = L("uZA"); u.zb = L("uZB"); u.zc = L("uZC"); u.zlo = L("uZLo"); u.zhi = L("uZHi");
    u.env = L("uEnv"); u.moonDir = L("uMoonDir"); u.skyGain = L("uSkyGain");
    sp.UT = {{L("uTerrain")},L("uGrass"),L("uRock"),L("uGrassNormal"),L("uRockNormal"),
             {L("uGrassTint")},{L("uRockTint")},L("uAurora")};
    u.fogIn = L("uFogIn"); u.fogOut = L("uFogOut"); u.fogInK = L("uFogInK"); u.fogOutK = L("uFogOutK");
    u.enc = L("uEnc"); u.debug = L("uDebug"); u.specGain = L("uSpecGain"); u.probeGain = L("uProbeGain");
    glUseProgram(sp.id);
    glUniform1i(u.base, 0); glUniform1i(u.nm, 1); glUniform1i(u.arm, 2); glUniform1i(u.shadow, 3); glUniform1i(u.probes, 4); glUniform1i(u.env, 5);
    glUniform1i(sp.UT.grass, 6); glUniform1i(sp.UT.rock, 7); glUniform1i(sp.UT.grassNormal, 8); glUniform1i(sp.UT.rockNormal, 9);
    return true;
}

bool Renderer::init(const char* envHdrPath, int shadowSize){
    m_shadowSize = shadowSize;
    const char* exts = (const char*)glGetString(GL_EXTENSIONS);
    m_hdr = exts && strstr(exts, "EXT_color_buffer_float");
    m_aniso = exts && strstr(exts,"EXT_texture_filter_anisotropic");
    if (!initSurfProg(m_surfOpaque, false) || !initSurfProg(m_surfAlpha, true)) return false;
    pDepth = gl_program(VS_DEPTH, FS_DEPTH);
    pShaft = gl_program(VS_POST, FS_SHAFT); pSsao = gl_program(VS_POST, FS_SSAO); pAoBlur = gl_program(VS_POST, FS_AOBLUR);
    pBright = gl_program(VS_POST, FS_BRIGHT); pBlur = gl_program(VS_POST, FS_BLUR); pPost = gl_program(VS_POST, FS_POST);
    if (!pDepth || !pShaft || !pSsao || !pAoBlur || !pBright || !pBlur || !pPost) return false;
    auto L = [&](GLuint p, const char* n){ return glGetUniformLocation(p, n); };
    UD.lvp = L(pDepth, "uLVP"); UD.m = L(pDepth, "uM");
    UShaft.d = L(pShaft, "uD"); UShaft.res = L(pShaft, "uRes"); UShaft.l = L(pShaft, "uL"); UShaft.lc = L(pShaft, "uLC"); UShaft.gain = L(pShaft, "uGain");
    UAo.d = L(pSsao, "uD"); UAo.res = L(pSsao, "uRes"); UAo.proj = L(pSsao, "uProj"); UAo.radius = L(pSsao, "uRadius");
    UAoBlur.t = L(pAoBlur, "uT"); UAoBlur.d = L(pAoBlur, "uD"); UAoBlur.res = L(pAoBlur, "uRes"); UAoBlur.dir = L(pAoBlur, "uDir");
    UBright.t = L(pBright, "uT"); UBright.res = L(pBright, "uRes"); UBright.enc = L(pBright, "uEnc");
    UBlur.t = L(pBlur, "uT"); UBlur.res = L(pBlur, "uRes"); UBlur.dir = L(pBlur, "uDir");
    UP.c = L(pPost, "uC"); UP.d = L(pPost, "uD"); UP.b = L(pPost, "uB"); UP.v = L(pPost, "uV"); UP.ao = L(pPost, "uAO"); UP.res = L(pPost, "uRes"); UP.time = L(pPost, "uTime");
    UP.exposure = L(pPost, "uExposure"); UP.bloom = L(pPost, "uBloom"); UP.kuwahara = L(pPost, "uKuwahara"); UP.grain = L(pPost, "uGrain");
    UP.debug = L(pPost, "uDebug"); UP.zn = L(pPost, "uZN"); UP.zf = L(pPost, "uZF"); UP.enc = L(pPost, "uEnc"); UP.aoStrength = L(pPost, "uAOStrength"); UP.shafts = L(pPost, "uShafts");
    UP.mask = L(pPost,"uMask"); UP.reflection = L(pPost,"uReflection"); UP.reflections = L(pPost,"uReflections");
    glUseProgram(pShaft); glUniform1i(UShaft.d, 0);
    glUseProgram(pSsao); glUniform1i(UAo.d, 0);
    glUseProgram(pAoBlur); glUniform1i(UAoBlur.t, 0); glUniform1i(UAoBlur.d, 1);
    glUseProgram(pBright); glUniform1i(UBright.t, 0);
    glUseProgram(pBlur); glUniform1i(UBlur.t, 0);
    glUseProgram(pPost); glUniform1i(UP.c, 0); glUniform1i(UP.d, 1); glUniform1i(UP.b, 2); glUniform1i(UP.v, 3); glUniform1i(UP.ao, 4);
    glUniform1i(UP.mask,5); glUniform1i(UP.reflection,6);
    // the environment
    if (envHdrPath && *envHdrPath){
        int w = 0, h = 0, c = 0; float* px = nx_stbi_loadf(envHdrPath, &w, &h, &c, 3);
        if (px && w > 0 && h > 0){
            std::vector<uint16_t> half((size_t)w*h*4);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++){
                size_t src = ((size_t)(h - 1 - y)*w + x)*3, dst = ((size_t)y*w + x)*4;        // flip: row 0 becomes the zenith
                // clamp inside half-float range: the photograph holds a street lamp at 10^7, and an Inf texel spreads through the mips as a black square
                half[dst] = f16(std::fmin(px[src], 50000.f)); half[dst+1] = f16(std::fmin(px[src+1], 50000.f)); half[dst+2] = f16(std::fmin(px[src+2], 50000.f)); half[dst+3] = f16(1.f);
            }
            free(px);
            glGenTextures(1, &m_env); glBindTexture(GL_TEXTURE_2D, m_env);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_HALF_FLOAT, half.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    if (!m_env) m_env = texFlat(0.0f, 0.0f, 0.0f);
    flat(m_flatWhite, 1.f, 1.f, 1.f); flat(m_flatNM, 0.5f, 0.5f, 1.f); flat(m_flatARM, 1.f, 0.6f, 0.f); flat(m_flatGrey, 0.5f, 0.5f, 0.5f); flat(m_flatBlack, 0.f, 0.f, 0.f);
    // the shadow array: four maps the lights take by index
    glGenTextures(1, &m_shadowTex); glBindTexture(GL_TEXTURE_2D_ARRAY, m_shadowTex);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_DEPTH_COMPONENT24, m_shadowSize, m_shadowSize, 4, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(4, m_shadowFbo);
    for (int slot = 0; slot < 4; ++slot){
        glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo[slot]);
        glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, m_shadowTex, 0, slot);
        constexpr GLenum none = GL_NONE;
        glDrawBuffers(1, &none); glReadBuffer(GL_NONE);
    }
    glGenVertexArrays(1, &m_vaoEmpty);
    auto makeTarget = [](GLuint& tex, GLenum internal, GLenum format, GLenum type, bool nearest){
        glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, nearest ? GL_NEAREST : GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return tex;
    };
    (void)makeTarget;
    glGenFramebuffers(1, &m_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    makeTarget(m_texC, 0, 0, 0, false); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texC, 0);
    makeTarget(m_texD, 0, 0, 0, true); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_texD, 0);
    glGenFramebuffers(1, &m_fboHalf);
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboHalf); makeTarget(m_texV, 0, 0, 0, false); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texV, 0);
    for (int i = 0; i < 2; i++){
        glGenFramebuffers(1, &m_fboAo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fboAo[i]); makeTarget(m_texAo[i], 0, 0, 0, false); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texAo[i], 0);
        glGenFramebuffers(1, &m_fboBloom[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fboBloom[i]); makeTarget(m_texBloom[i], 0, 0, 0, false); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_texBloom[i], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

void Renderer::resize(int w, int h){
    if (w <= 0 || h <= 0 || (w == m_w && h == m_h)) return;
    m_w = w; m_h = h;
    int hw = std::max(1, w/2), hh = std::max(1, h/2);
    GLenum type = m_hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE;
    glBindTexture(GL_TEXTURE_2D, m_texC); glTexImage2D(GL_TEXTURE_2D, 0, m_hdr ? GL_RGBA16F : GL_RGBA8, w, h, 0, GL_RGBA, type, nullptr);
    glBindTexture(GL_TEXTURE_2D, m_texD); glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glBindTexture(GL_TEXTURE_2D, m_texV); glTexImage2D(GL_TEXTURE_2D, 0, m_hdr ? GL_RGBA16F : GL_RGBA8, hw, hh, 0, GL_RGBA, type, nullptr);
    for (int i = 0; i < 2; i++){
        glBindTexture(GL_TEXTURE_2D, m_texAo[i]); glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, hw, hh, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, m_texBloom[i]); glTexImage2D(GL_TEXTURE_2D, 0, m_hdr ? GL_RGBA16F : GL_RGBA8, hw, hh, 0, GL_RGBA, type, nullptr);
    }
    resizeReflections();
    if (!m_checked){
        m_checked = true;
        for (GLenum e = glGetError(); e != GL_NO_ERROR; e = glGetError()) printf("renderer: GL error 0x%X\n", e);
    }
}

void Renderer::resizeReflections(){
    if (!pReflection || m_w <= 0) return;
    glBindTexture(GL_TEXTURE_2D,m_texReflector);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,m_w,m_h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glBindTexture(GL_TEXTURE_2D,m_texReflection);
    glTexImage2D(GL_TEXTURE_2D,0,m_hdr ? GL_RGBA16F : GL_RGBA8,std::max(1,m_w/2),std::max(1,m_h/2),
                 0,GL_RGBA,m_hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE,nullptr);
}

// the renderer uploads lazily, by material; the host lets the CPU copies go once the page has started,
// so everything is put on the GPU before that
void Renderer::warmTextures(){
    m_materialTextures.resize(matCount());
    for (size_t m = 0; m < matCount(); m++){
        MatTex& t = matTex((int)m); if (!t.albedo.w) continue;
        std::string key = t.source.empty() ? std::string("mat") + std::to_string(m) : t.source + (matDef((int)m).inlay ? "#" + std::to_string(m) : "");
        auto& gpu = m_materialTextures[m];
        gpu.base = texFor(t.albedo, key, true);
        if (t.hasN) gpu.nm = texFor(t.normal, key + "|n", false);
        if (t.hasA) gpu.arm = texFor(t.arm, key + "|a", false);
    }
}

void Renderer::setStatic(const MeshBuilder& mb){
    for (auto& b : m_static) meshFree(b.buf);
    m_static.clear();
    m_reflectors.clear();
    for (auto& cache : m_shadowCache) cache.valid = false;
    struct Triangle { int mat; uint32_t cell; size_t index; };
    std::vector<Triangle> order; order.reserve(mb.v.size()/3);
    for (size_t i=0; i+2<mb.v.size(); i+=3){
        const Vert& a=mb.v[i], &b=mb.v[i+1], &c=mb.v[i+2];
        const int mat=(int)a.mt;
        uint32_t cell=0;
        if (matDef(mat).mode != MM_GLASS){
            const int x=(int)std::floor((a.px+b.px+c.px)/9.f), z=(int)std::floor((a.pz+b.pz+c.pz)/9.f);
            cell=(uint32_t(uint16_t(z+32768))<<16) | uint16_t(x+32768);
        }
        order.push_back({mat,cell,i});
    }
    std::sort(order.begin(),order.end(),[](const Triangle& a,const Triangle& b){
        if (a.mat != b.mat) return a.mat < b.mat;
        if (a.cell != b.cell) return a.cell < b.cell;
        return a.index < b.index;
    });
    MeshBuilder cur; int curMat = -1;
    uint32_t cell = 0;
    std::vector<int> ends;
    int chunkStart = 0;
    auto flush = [&](){
        if (cur.v.empty()) return;
        const MatDef& d = matDef(curMat);
        const bool cast = matTex(curMat).albedo.w && d.mode != MM_UNLIT && d.mode != MM_GLASS &&
            d.mode != MM_SKY && !d.alphaCoverage && d.wind == 0.f;
        Batch b{curMat, meshUpload(cur), {}, {}, cast};
        const bool chunked = cur.v.size() > CHUNK_VERTS && d.mode != MM_GLASS && d.mode != MM_SKY;
        auto boundsFor = [&](int start,int end){
            Bounds bounds;
            for (int i=start;i<end;++i){
                const Vert& v=cur.v[i]; bounds.add({v.px,v.py,v.pz});
            }
            bounds.lo.x -= d.wind; bounds.hi.x += d.wind;
            bounds.lo.z -= d.wind; bounds.hi.z += d.wind;
            b.bounds.add(bounds.lo); b.bounds.add(bounds.hi);
            return bounds;
        };
        const int count = (int)cur.v.size();
        if (chunked){
            ends.push_back(count);
            int start = 0;
            b.chunks.reserve(ends.size());
            for (int end : ends){ b.chunks.push_back({boundsFor(start,end),end}); start = end; }
        } else {
            const Bounds bounds = boundsFor(0,count);
            if (cast) b.chunks.push_back({bounds,count});
        }
        if (d.reflection > 0.f && d.mode == MM_SURF && matTex(curMat).albedo.w)
            m_reflectors.push_back(b.bounds);
        m_static.push_back(std::move(b)); cur.clear(); ends.clear(); chunkStart = 0;
    };
    for (size_t idx = 0; idx < order.size();){
        const int mat = order[idx].mat;
        size_t runEnd = idx + 1;
        while (runEnd < order.size() && order[runEnd].mat == mat) ++runEnd;
        curMat = mat;
        cur.v.reserve((runEnd - idx) * 3);
        for (; idx < runEnd; ++idx){
            const auto& o = order[idx];
            const int offset = (int)cur.v.size();
            if (offset > chunkStart && (o.cell != cell || offset - chunkStart == CHUNK_VERTS)){
                ends.push_back(offset); chunkStart = offset;
            }
            cell = o.cell;
            cur.v.insert(cur.v.end(),mb.v.begin()+o.index,mb.v.begin()+o.index+3);
        }
        flush();
    }
    if (!m_reflectors.empty() && !pReflection){
        pReflection = gl_program(VS_POST,FS_REFLECTION);
        if (!pReflection) return;
        auto L = [&](const char* name){ return glGetUniformLocation(pReflection,name); };
        UTrace = {L("uScene"),L("uDepth"),L("uMask"),L("uRes"),L("uProj"),L("uPlanes"),L("uEnc")};
        glUseProgram(pReflection);
        glUniform1i(UTrace.scene,0); glUniform1i(UTrace.depth,1); glUniform1i(UTrace.mask,2);
        auto target = [](GLuint& tex,GLint filter){
            glGenTextures(1,&tex); glBindTexture(GL_TEXTURE_2D,tex);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        };
        target(m_texReflector,GL_NEAREST);
        target(m_texReflection,GL_LINEAR);
        resizeReflections();
        glBindFramebuffer(GL_FRAMEBUFFER,m_fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT1,GL_TEXTURE_2D,m_texReflector,0);
        glGenFramebuffers(1,&m_fboReflection);
        glBindFramebuffer(GL_FRAMEBUFFER,m_fboReflection);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,m_texReflection,0);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
    }
}

void Renderer::setDetails(std::span<const DetailGroup> groups){
    meshFree(m_detailBuffer);
    m_details.clear();
    m_detailDraws.clear();
    for (auto& cache : m_shadowCache) cache.valid = false;
    if (groups.empty()) return;
    m_details.reserve(groups.size());
    MeshBuilder combined;
    size_t vertices = 0;
    for (const auto& g : groups) vertices += g.near.v.size() + g.far.v.size() + g.shadow.v.size();
    combined.v.reserve(vertices);
    auto append = [&](const MeshBuilder& source){
        const int start = (int)combined.v.size();
        combined.v.insert(combined.v.end(), source.v.begin(), source.v.end());
        return start;
    };
    auto surfaces = [&](const MeshBuilder& source, Bounds& bounds){
        DetailRange range{(int)m_detailDraws.size(),0};
        if (source.v.empty()) return range;
        const int first = append(source), n = (int)source.v.size();
        for (int i = 0; i < n;){
            const int begin = i, mat = (int)source.v[i].mt;
            const float wind = matDef(mat).wind;
            do {
                for (int j = 0; j < 3; ++j){
                    const Vert& v = source.v[i+j];
                    bounds.add({v.px-wind,v.py,v.pz-wind});
                    bounds.add({v.px+wind,v.py,v.pz+wind});
                }
                i += 3;
            } while (i < n && source.v[i].mt == mat);
            m_detailDraws.push_back({mat,first+begin,i-begin});
            ++range.count;
        }
        return range;
    };
    for (const auto& g : groups){
        Detail d{};
        d.center = g.center;
        const float start = std::max(0.f, g.switchDistance - g.fadeWidth*.5f);
        const float end = std::max(start, g.switchDistance + g.fadeWidth*.5f);
        d.start2 = start*start;
        d.end2 = end*end;
        d.nearDraws = surfaces(g.near,d.bounds);
        d.farDraws = surfaces(g.far,d.bounds);
        d.shadow = {append(g.shadow),(int)g.shadow.v.size()};
        for (const Vert& v : g.shadow.v) d.shadowBounds.add({v.px,v.py,v.pz});
        m_details.push_back(d);
    }
    if (!combined.v.empty()) m_detailBuffer = meshUpload(combined);
}

void Renderer::setFurniture(const std::vector<GModel>* models, const std::vector<GInstance>* inst){
    m_models = models; m_inst = inst;
    m_placements.clear(); m_primMatrices.clear();
    m_modelInstances.clear(); m_blendInstances.clear();
    for (auto& cache : m_shadowCache) cache.valid = false;
    if (!models || !inst) return;
    m_placements.reserve(inst->size());
    m_modelInstances.resize(models->size());
    size_t primCount = 0;
    for (const GInstance& fi : *inst) primCount += (*models)[fi.model].prims.size();
    m_primMatrices.reserve(primCount);
    for (size_t ii = 0; ii < inst->size(); ++ii){
        const GInstance& fi = (*inst)[ii];
        const GModel& gm = (*models)[fi.model];
        Placement place{{}, m_primMatrices.size()};
        M4 pm = gltfPlace(gm.cpu, fi.pos, fi.yaw, fi.h, fi.roll, fi.node);
        const V3 lo = gm.bmin, hi = gm.bmax; // node overrides placement, not the primitives drawn
        for (int k = 0; k < 8; ++k)
            place.bounds.add(pm.point({k & 1 ? hi.x : lo.x, k & 2 ? hi.y : lo.y, k & 4 ? hi.z : lo.z}));
        for (const GPrim& p : gm.prims) m_primMatrices.push_back(M4::mul(pm, p.nm));
        m_placements.push_back(place);
        m_modelInstances[fi.model].push_back((uint32_t)ii);
        if (gm.hasBlend) m_blendInstances.push_back((uint32_t)ii);
    }
}

void Renderer::setProbes(const ProbeAtlas& atlas){
    m_probes = atlas;
    CpuTex t; t.w = atlas.w; t.h = atlas.h; t.px = atlas.px; t.wrap = false;
    GLuint tex = texUpload(t, false, false);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);       // never a mip: it would blend one face's probes into another's
    if (m_probeTex) glDeleteTextures(1, &m_probeTex);
    m_probeTex = tex;
}

void Renderer::setLights(const Light* lights, int count){
    // dynamic lights first (their diffuse is analytic), then the static ones (specular only; diffuse is baked)
    m_lightOrder.clear();
    m_lightOrder.reserve(MAXL);
    for (int i = 0; i < count && m_lightOrder.size() < MAXL; ++i)
        if (lights[i].dynamic) m_lightOrder.push_back(&lights[i]);
    for (int i = 0; i < count && m_lightOrder.size() < MAXL; ++i)
        if (!lights[i].dynamic) m_lightOrder.push_back(&lights[i]);
}

void Renderer::buildLights(const Frustum& frustum){
    int mask = 0, n = 0, ndyn = 0;
    for (const Light* light : m_lightOrder){
        const Light& L = *light;
        if (L.intensity == 0.f || (!L.directional && !frustum.intersects(L.pos,L.radius*2.5f))) continue;
        const int i = n++;
        if (L.dynamic) ++ndyn;
        if (L.shadow >= 0 && L.shadow < 4 && m_shadows[L.shadow].slot >= 0) mask |= 1 << L.shadow;
        m_frame.lp[i*4] = L.pos.x; m_frame.lp[i*4+1] = L.pos.y; m_frame.lp[i*4+2] = L.pos.z; m_frame.lp[i*4+3] = L.directional ? -1.f : L.radius;
        m_frame.lc[i*4] = L.col.x; m_frame.lc[i*4+1] = L.col.y; m_frame.lc[i*4+2] = L.col.z; m_frame.lc[i*4+3] = L.intensity;
        m_frame.ls[i*4] = L.dir.x; m_frame.ls[i*4+1] = L.dir.y; m_frame.ls[i*4+2] = L.dir.z; m_frame.ls[i*4+3] = (float)L.shadow;
    }
    m_frame.ln = n;
    m_frame.ndyn = ndyn;
    m_frame.shadowMask = m_debug == 9 ? 0 : mask;
    m_frameStats.activeLights = n;
}

void Renderer::syncSurfZones(SurfProg& sp){
    glUseProgram(sp.id);
    glUniform4fv(sp.U.za, MAXZ, m_zoneZa); glUniform4fv(sp.U.zb, MAXZ, m_zoneZb); glUniform4fv(sp.U.zc, MAXZ, m_zoneZc);
    glUniform4fv(sp.U.zlo, MAXZ, m_zoneZlo); glUniform4fv(sp.U.zhi, MAXZ, m_zoneZhi);
    glUniform1i(sp.U.nzones, m_nzones);
    glUniform2f(sp.U.probeTexel, 1.f/std::max(1, m_probes.w), 1.f/std::max(1, m_probes.h));
}

void Renderer::setZones(const Zone* zones, int count){
    m_nzones = std::min(count, MAXZ);
    std::memset(m_zoneZa, 0, sizeof m_zoneZa); std::memset(m_zoneZb, 0, sizeof m_zoneZb); std::memset(m_zoneZc, 0, sizeof m_zoneZc);
    std::memset(m_zoneZlo, 0, sizeof m_zoneZlo); std::memset(m_zoneZhi, 0, sizeof m_zoneZhi);
    for (int i = 0; i < m_nzones; i++){
        for (auto& q : m_probes.grids) if (q.zone == i){
            m_zoneZa[i*4] = q.mn.x; m_zoneZa[i*4+1] = q.mn.y; m_zoneZa[i*4+2] = q.mn.z; m_zoneZa[i*4+3] = q.spacing;
            m_zoneZb[i*4] = (float)q.nx; m_zoneZb[i*4+1] = (float)q.ny; m_zoneZb[i*4+2] = (float)q.nz; m_zoneZb[i*4+3] = (float)q.x0; m_zoneZc[i*4] = (float)q.y0;
        }
        m_zoneZlo[i*4] = zones[i].mn.x; m_zoneZlo[i*4+1] = zones[i].mn.y; m_zoneZlo[i*4+2] = zones[i].mn.z;
        m_zoneZhi[i*4] = zones[i].mx.x; m_zoneZhi[i*4+1] = zones[i].mx.y; m_zoneZhi[i*4+2] = zones[i].mx.z;
    }
    syncSurfZones(m_surfOpaque);
    syncSurfZones(m_surfAlpha);
}

void Renderer::setShadows(std::span<const Shadow> slots){
    for (Shadow& s : m_shadows) s.slot = -1;
    for (const Shadow& s : slots) if (s.slot >= 0 && s.slot < 4) m_shadows[s.slot] = s;
}
void Renderer::setDebug(int mode){
    if ((m_debug == 13) != (mode == 13))
        for (auto& cache : m_shadowCache) cache.valid = false;
    m_debug = mode;
}

void Renderer::syncSurfFrame(SurfProg& sp){
    sp.syncedFrame = m_frameId;
    auto& u = sp.U;
    const Grade& g = m_frame.g;
    glUniformMatrix4fv(u.vp, 1, false, m_frame.vp.m);
    if (m_frame.reflections) glUniformMatrix4fv(sp.UR.view, 1, false, m_frame.view.m);
    glUniform1f(u.time, m_frame.time);
    if (sp.uDetailFade >= 0) glUniform1f(sp.uDetailFade, 1.f);
    glUniform3f(u.eye, m_frame.cam.pos.x, m_frame.cam.pos.y, m_frame.cam.pos.z);
    glUniform3f(u.fogIn, g.fogIndoor.x, g.fogIndoor.y, g.fogIndoor.z);
    glUniform3f(u.fogOut, g.fogOutdoor.x, g.fogOutdoor.y, g.fogOutdoor.z);
    glUniform1f(u.fogInK, g.fogIndoorK); glUniform1f(u.fogOutK, g.fogOutdoorK);
    glUniform1i(u.debug, m_debug >= 6 ? m_debug : 0);
    glUniform1f(u.enc, m_hdr ? 0.f : 1.f);
    glUniform1f(u.specGain, 0.6f);
    glUniform1f(u.probeGain, g.probeGain);
    glUniform1f(u.skyGain, g.skyGain);
    glUniform1f(sp.UT.aurora, g.aurora);
    glUniform3f(u.moonDir, g.moonDir.x, g.moonDir.y, g.moonDir.z);
    glUniform4fv(u.lp, m_frame.ln, m_frame.lp);
    glUniform4fv(u.lc, m_frame.ln, m_frame.lc);
    glUniform4fv(u.ls, m_frame.ln, m_frame.ls);
    glUniform1i(u.ln, m_frame.ln);
    glUniform1i(u.ndyn, m_frame.ndyn);
    glUniform1i(u.shadowMask, m_frame.shadowMask);
    glUniformMatrix4fv(u.lvp, 4, false, m_frame.lvp);
    glUniform4fv(u.biasC, 1, m_frame.bc);
    glUniform4fv(u.biasS, 1, m_frame.bs);
}

void Renderer::useSurface(bool allowDiscard){
    SurfProg* target = allowDiscard ? &m_surfAlpha : &m_surfOpaque;
    if (m_surf == target && target->syncedFrame == m_frameId) return;
    if (m_surf != target){
        m_surf = target;
        glUseProgram(target->id);
        m_boundMat = -1;
        m_boundAlphaTest = -1;
        ++m_frameStats.progSwitches;
    }
    if (target->syncedFrame != m_frameId) syncSurfFrame(*target);
}

void Renderer::resetDrawState(){
    std::fill(std::begin(m_boundTex), std::end(m_boundTex), 0u);
    m_boundVao = 0;
    m_blendMode = -1;
    m_boundMat = -1;
    m_boundAlphaTest = -1;
    m_surf = nullptr;
}

void Renderer::bindTex(int unit, GLuint tex){
    if (m_boundTex[unit] == tex) return;
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, tex);
    m_boundTex[unit] = tex;
    ++m_frameStats.texBinds;
}

void Renderer::bindVao(GLuint vao){
    if (m_boundVao == vao) return;
    glBindVertexArray(vao);
    m_boundVao = vao;
    ++m_frameStats.vaoBinds;
}

void Renderer::setBlendAdditive(bool additive){
    const int mode = additive ? 1 : 0;
    if (m_blendMode == mode) return;
    glBlendFunc(additive ? GL_ONE : GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    m_blendMode = mode;
}

void Renderer::applyMaterial(int mat, bool alphaTest){
    if (m_boundMat == mat && m_boundAlphaTest == (int)alphaTest) return;
    m_boundMat = mat;
    m_boundAlphaTest = (int)alphaTest;
    ++m_frameStats.matApplies;
    auto& u = m_surf->U;
    auto& ut = m_surf->UT;
    const MatDef& d = matDef(mat);
    const auto& gpu = m_materialTextures[mat];
    bindTex(0, gpu.base);
    bindTex(1, gpu.nm ? gpu.nm : flat(m_flatNM, 0.5f, 0.5f, 1.f));
    bindTex(2, gpu.arm ? gpu.arm : flat(m_flatARM, 1.f, 0.6f, 0.f));
    u.hasnm.set(gpu.nm != 0); u.hasarm.set(gpu.arm != 0);
    u.wind.set(d.wind);
    u.opacity.set(0.f);
    u.tint.set(d.tint); u.scale.set(d.scale); u.proj.set(d.proj); u.mode.set(d.mode);
    const bool terrain = d.terrainGrass >= 0 && d.terrainRock >= 0;
    ut.active.set(terrain);
    if (terrain){
        const auto& grass = m_materialTextures[d.terrainGrass]; const auto& rock = m_materialTextures[d.terrainRock];
        bindTex(6, grass.base);
        bindTex(7, rock.base);
        bindTex(8, grass.nm);
        bindTex(9, rock.nm);
        ut.grassTint.set(matDef(d.terrainGrass).tint); ut.rockTint.set(matDef(d.terrainRock).tint);
    }
    u.emis.set(d.emis); u.emisColor.set({1.f,1.f,1.f});
    u.rough.set(d.rough); u.metal.set(d.metal); u.sheen.set(d.sheen);
    u.inlay.set(d.inlay != nullptr); u.inlayColor.set(d.inlayColor); u.inlayRough.set(d.inlayRough);
    u.alphaTest.set(alphaTest);
    // how this material blends, should it be drawn in a blended pass
    setBlendAdditive(d.additive);
    u.additive.set(d.additive);
}

void Renderer::drawStatic(int pass, const Frustum& frustum, bool reflections){
    if (m_debug == 14) return;
    M4 id;
    float strength = 0.f;
    SurfProg* lastSurf = nullptr;
    for (auto& b : m_static){
        if (!m_materialTextures[b.mat].base || !frustum.intersects(b.bounds)) continue;
        const MatDef& d = matDef(b.mat);
        if (pass == 2 ? d.mode != MM_SKY : pass == 1 ? d.mode != MM_GLASS : d.mode == MM_GLASS || d.mode == MM_SKY) continue;
        const bool allowDiscard = (m_debug == 8 || m_debug == 9) || d.alphaCoverage;
        useSurface(allowDiscard);
        if (m_surf != lastSurf){
            if (lastSurf && strength != 0.f){ glUniform1f(lastSurf->UR.strength, 0.f); strength = 0.f; }
            glUniformMatrix4fv(m_surf->U.m, 1, false, id.m);
            lastSurf = m_surf;
        }
        applyMaterial(b.mat,d.alphaCoverage);
        if (reflections && strength != d.reflection){ strength = d.reflection; glUniform1f(m_surf->UR.strength,strength); }
        if (b.chunks.size() > 1){
            const int prevDraws = m_frameStats.drawCalls;
            drawChunks(b.buf.vao,b.chunks,frustum,false);
            m_frameStats.staticDraws += m_frameStats.drawCalls - prevDraws;
        } else {
            bindVao(b.buf.vao);
            glDrawArrays(GL_TRIANGLES,0,b.buf.count);
            ++m_frameStats.drawCalls; ++m_frameStats.staticDraws;
            m_frameStats.triangles += b.buf.count / 3;
        }
    }
    if (lastSurf && strength != 0.f) glUniform1f(lastSurf->UR.strength,0.f);
}

void Renderer::drawDetails(const Frustum& frustum, V3 eye){
    if (m_details.empty() || m_debug == 14) return;
    M4 id;
    bindVao(m_detailBuffer.vao);
    float boundFade = 1.f;
    SurfProg* lastSurf = nullptr;
    auto draw = [&](DetailRange range, float fade){
        if (range.count == 0) return;
        for (int i = range.first; i < range.first + range.count; ++i){
            const auto& piece = m_detailDraws[i];
            if (!m_materialTextures[piece.mat].base) continue;
            const bool alphaCov = matDef(piece.mat).alphaCoverage;
            const bool allowDiscard = (m_debug == 8 || m_debug == 9) || alphaCov || fade != 1.f;
            useSurface(allowDiscard);
            if (m_surf != lastSurf){
                glUniformMatrix4fv(m_surf->U.m, 1, false, id.m);
                if (m_surf->uDetailFade >= 0) glUniform1f(m_surf->uDetailFade, fade);
                boundFade = fade;
                lastSurf = m_surf;
            } else if (fade != boundFade){
                if (m_surf->uDetailFade >= 0) glUniform1f(m_surf->uDetailFade, fade);
                boundFade = fade;
            }
            applyMaterial(piece.mat, alphaCov);
            glDrawArrays(GL_TRIANGLES,piece.first,piece.count);
            ++m_frameStats.drawCalls; ++m_frameStats.detailDraws;
            m_frameStats.triangles += piece.count / 3;
        }
    };
    for (const Detail& d : m_details){
        if (!d.nearDraws.count && !d.farDraws.count) continue;
        if (!frustum.intersects(d.bounds)) continue;
        const V3 diff = eye - d.center;
        const float dist2 = dot(diff,diff);
        if (dist2 <= d.start2) draw(d.nearDraws,1.f);
        else if (dist2 >= d.end2) draw(d.farDraws,1.f);
        else {
            const float t = (dist2 - d.start2)/(d.end2 - d.start2);
            draw(d.nearDraws,1.f-t);
            draw(d.farDraws,t-1.f);
        }
    }
    if (lastSurf && lastSurf->uDetailFade >= 0 && boundFade != 1.f) glUniform1f(lastSurf->uDetailFade,1.f);
}

void Renderer::drawDetailShadows(const Frustum& frustum){
    if (m_details.empty()) return;
    bindVao(m_detailBuffer.vao);
    for (const Detail& d : m_details) if (d.shadow.count && frustum.intersects(d.shadowBounds)){
        glDrawArrays(GL_TRIANGLES,d.shadow.first,d.shadow.count);
        ++m_shadowStats.draws;
        m_shadowStats.elements += d.shadow.count;
        ++m_frameStats.drawCalls; ++m_frameStats.shadowDraws;
        m_frameStats.shadowTriangles += d.shadow.count / 3;
    }
}

void Renderer::drawFurniture(int pass, const Frustum& frustum, const std::function<bool(int)>& visible){
    if (!m_models || !m_inst || m_debug == 13) return;
    if (pass >= 0){
        useSurface(m_debug == 8 || m_debug == 9);
        m_surf->U.wind.set(0.f); m_surf->UT.active.set(0); m_surf->U.additive.set(0);
        m_boundMat = -1; m_boundAlphaTest = -1;
    }
    auto setupPrim = [&](const GMat& mt){
        auto& u = m_surf->U;
        const float em = mt.cpu.emis[0] + mt.cpu.emis[1] + mt.cpu.emis[2];
        bindTex(0, (mt.base && !mt.cpu.glow) ? mt.base : flat(m_flatWhite, 1.f, 1.f, 1.f));   // a lamp's glass is white: its own texture is the dark pane
        bindTex(1, mt.nm ? mt.nm : flat(m_flatNM, 0.5f, 0.5f, 1.f));
        bindTex(2, mt.arm ? mt.arm : flat(m_flatARM, 1.f, 0.6f, 0.f));
        u.hasnm.set(mt.nm != 0); u.hasarm.set(mt.arm != 0);
        u.opacity.set(mt.cpu.baseFactor[3]);
        u.scale.set(1.f); u.proj.set(PR_UV);
        const bool lamp = mt.cpu.glow;
        u.mode.set(mt.cpu.flame ? MM_UNLIT : (mt.cpu.blend && !lamp ? MM_GLASS : (em > 0.01f || lamp ? MM_EMISSIVE : MM_SURF)));
        u.emis.set(mt.cpu.flame ? 1.3f : (lamp ? 0.85f : em * 0.9f));
        u.emisColor.set({lamp ? 1.f : (mt.cpu.emis[0] > 0.f ? mt.cpu.emis[0] : 1.f), lamp ? 0.72f : (mt.cpu.emis[1] > 0.f ? mt.cpu.emis[1] : 1.f), lamp ? 0.42f : (mt.cpu.emis[2] > 0.f ? mt.cpu.emis[2] : 1.f)});
        u.inlay.set(0); u.alphaTest.set(0);
        return em;
    };
    auto setInstanceDye = [&](const GMat& mt, const GInstance& fi, float em){
        auto& u = m_surf->U;
        const V3 dye = em > 0.01f ? V3{1.f,1.f,1.f} : fi.dye;
        u.tint.set({mt.cpu.baseFactor[0]*dye.x,mt.cpu.baseFactor[1]*dye.y,mt.cpu.baseFactor[2]*dye.z});
        const bool cloth = fi.dye.x < 0.99f || fi.dye.y < 0.99f || fi.dye.z < 0.99f;      // a dyed scan is upholstery: its own roughness map is for the cloth it was
        u.rough.set(cloth ? 0.78f : -1.f); u.metal.set(cloth ? 0.f : -1.f); u.sheen.set(cloth ? 0.3f : 0.f);
    };
    auto drawPrim = [&](const GPrim& p, bool shadow){
        if (p.ibo) glDrawElements(GL_TRIANGLES, p.count, GL_UNSIGNED_INT, 0); else glDrawArrays(GL_TRIANGLES, 0, p.count);
        ++m_frameStats.drawCalls;
        if (shadow){
            ++m_shadowStats.draws; m_shadowStats.elements += p.count;
            ++m_frameStats.shadowDraws; m_frameStats.shadowTriangles += p.count / 3;
        } else {
            ++m_frameStats.furnitureDraws; m_frameStats.triangles += p.count / 3;
        }
    };
    if (pass == 1){
        for (uint32_t ii : m_blendInstances){
            if (visible && !visible((int)ii)) continue;
            const GInstance& fi = (*m_inst)[ii]; const GModel& gm = (*m_models)[fi.model];
            if (!gm.ok) continue;
            const Placement& place = m_placements[ii];
            if (!frustum.intersects(place.bounds)) continue;
            for (size_t i = 0; i < gm.prims.size(); ++i){
                const GPrim& p = gm.prims[i];
                const GMat& mt = gm.mats[p.mat];
                if (!mt.cpu.blend) continue;
                const float em = setupPrim(mt);
                setInstanceDye(mt, fi, em);
                glUniformMatrix4fv(m_surf->U.m, 1, false, m_primMatrices[place.matrixStart + i].m);
                bindVao(p.vao);
                drawPrim(p, false);
            }
        }
        return;
    }
    for (size_t mi = 0; mi < m_modelInstances.size(); ++mi){
        const auto& instances = m_modelInstances[mi];
        if (instances.empty()) continue;
        const GModel& gm = (*m_models)[mi];
        if (!gm.ok || (pass == 0 && !gm.hasOpaque)) continue;
        m_visibleInstances.clear();
        for (uint32_t ii : instances){
            if (visible && !visible((int)ii)) continue;
            if (pass < 0 && !(*m_inst)[ii].castShadow) continue;                      // a lamp does not shadow its own light
            if (frustum.intersects(m_placements[ii].bounds)) m_visibleInstances.push_back(ii);
        }
        if (m_visibleInstances.empty()) continue;
        for (size_t i = 0; i < gm.prims.size(); ++i){
            const GPrim& p = gm.prims[i];
            const GMat& mt = gm.mats[p.mat];
            if (mt.cpu.blend || (pass < 0 && mt.cpu.flame)) continue;                  // the shadow pass: opaque only
            bindVao(p.vao);
            if (pass < 0){
                for (uint32_t ii : m_visibleInstances){
                    glUniformMatrix4fv(UD.m, 1, false, m_primMatrices[m_placements[ii].matrixStart + i].m);
                    drawPrim(p, true);
                }
                continue;
            }
            const float em = setupPrim(mt);
            for (uint32_t ii : m_visibleInstances){
                setInstanceDye(mt, (*m_inst)[ii], em);
                glUniformMatrix4fv(m_surf->U.m, 1, false, m_primMatrices[m_placements[ii].matrixStart + i].m);
                drawPrim(p, false);
            }
        }
    }
}

void Renderer::drawChunks(GLuint vao, const std::vector<Chunk>& chunks, const Frustum& frustum, bool shadow){
    // Merge across short gaps: submitting one extra chunk is cheaper than another WebGL draw.
    const size_t n = chunks.size();
    for (size_t i = 0; i < n;){
        if (!frustum.intersects(chunks[i].bounds)){ ++i; continue; }
        const int start = i ? chunks[i-1].end : 0;
        size_t last = i++;
        while (i < n && chunks[i-1].end - chunks[last].end < CHUNK_VERTS){
            if (frustum.intersects(chunks[i].bounds)) last = i;
            ++i;
        }
        const int elements = chunks[last].end - start;
        bindVao(vao);
        glDrawArrays(GL_TRIANGLES, start, elements);
        ++m_frameStats.drawCalls;
        if (shadow){
            ++m_shadowStats.draws; m_shadowStats.elements += elements;
            ++m_frameStats.shadowDraws; m_frameStats.shadowTriangles += elements / 3;
        } else {
            m_frameStats.triangles += elements / 3;
        }
    }
}

void Renderer::uploadDynamic(const MeshBuilder& dyn, const DynRanges& r, bool shadowBounds){
    int n = std::max(r.total, 0);
    m_dynShadowDirty = false;
    if (shadowBounds){
        const size_t castCount = (size_t)std::max(r.cast, 0);
        const bool sameCast = castCount == m_lastCastVerts.size() &&
            (castCount == 0 || std::memcmp(m_lastCastVerts.data(), dyn.v.data(), castCount * sizeof(Vert)) == 0);
        if (!sameCast){
            m_dynShadowDirty = true;
            m_lastCastVerts.assign(dyn.v.begin(), dyn.v.begin() + castCount);
        }
    } else if (!m_lastCastVerts.empty()){
        m_lastCastVerts.clear();
        m_dynShadowDirty = true;
    }
    m_dynShadowBounds.assign(shadowBounds ? (r.cast + CHUNK_VERTS - 1) / CHUNK_VERTS : 0, {});
    for (size_t i=0;i<m_dynShadowBounds.size();++i)
        m_dynShadowBounds[i].end = std::min(r.cast,(int)(i+1)*CHUNK_VERTS);
    if (n > m_dynCap){
        m_dynCap = std::max(n, m_dynCap * 2);
        if (m_dynVao) glDeleteVertexArrays(1, &m_dynVao); if (m_dynVbo) glDeleteBuffers(1, &m_dynVbo);
        glGenVertexArrays(1, &m_dynVao); glGenBuffers(1, &m_dynVbo);
        if (!m_dynIbo) glGenBuffers(1, &m_dynIbo);
        glBindVertexArray(m_dynVao); glBindBuffer(GL_ARRAY_BUFFER, m_dynVbo);
        m_boundVao = m_dynVao;
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m_dynCap * sizeof(Vert), nullptr, GL_STREAM_DRAW);
        GLsizei st = sizeof(Vert);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
        glEnableVertexAttribArray(3); glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, st, (void*)32);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_dynIbo);
        glBindVertexArray(0);
        m_boundVao = 0;
    }
    if (!m_dynVao) return;
    glBindBuffer(GL_ARRAY_BUFFER, m_dynVbo);
    if (n) glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)n * sizeof(Vert), dyn.v.data());
    // bucket the triangles by (material, range) so each draws with its own uniforms, in range order
    int bounds[5] = {0, r.cast, r.cards, r.blend, r.total};
    const int materials = (int)m_materialTextures.size();
    const bool sizeChanged = m_dynLayout.cast != r.cast || m_dynLayout.cards != r.cards ||
        m_dynLayout.blend != r.blend || m_dynLayout.total != r.total;
    bool changed = sizeChanged;
    m_dynMaterials.resize(n/3);
    for (int i=0; i+2<n; i+=3){
        const uint16_t mat = (uint16_t)dyn.v[i].mt;
        changed |= m_dynMaterials[i/3] != mat;
        m_dynMaterials[i/3] = mat;
        if (i < r.cast && shadowBounds){
            Bounds& b=m_dynShadowBounds[i/CHUNK_VERTS].bounds;
            for (int j=i;j<i+3;++j){ const Vert& v=dyn.v[j]; b.add({v.px,v.py,v.pz}); }
        }
    }
    if (!changed) return;
    m_dynLayout = r;
    // Most materials already occupy a single run, notably the snow whose count changes
    // every frame. Index only disjoint runs, and upload only when those indices change.
    m_dynSpans.assign(materials*4,{});
    for (int w=0;w<4;++w) for (int i=bounds[w];i+2<bounds[w+1] && i+2<n;i+=3){
        DynSpan& span = m_dynSpans[w*materials+m_dynMaterials[i/3]];
        if (span.count == 0) span.first = i;
        span.count += 3; span.end = i+3;
    }
    m_dynBuckets.clear();
    int total = 0, sparseEnd[4] = {};
    for (int i=0;i<materials*4;++i){
        DynSpan& span = m_dynSpans[i];
        if (span.count == 0) continue;
        const bool indexed = span.end - span.first != span.count;
        span.offset = indexed ? total : -1;
        m_dynBuckets.push_back({i%materials,i/materials,indexed ? total : span.first,span.count,indexed});
        if (indexed){ total += span.count; sparseEnd[i/materials] = std::max(sparseEnd[i/materials],span.end); }
    }
    m_dynIndexScratch.resize(total);
    for (int w=0;w<4;++w) for (int i=bounds[w];i<sparseEnd[w];i+=3){
        int& at = m_dynSpans[w*materials+m_dynMaterials[i/3]].offset;
        if (at < 0) continue;
        m_dynIndexScratch[at++] = i; m_dynIndexScratch[at++] = i+1; m_dynIndexScratch[at++] = i+2;
    }
    if (m_dynIndexScratch != m_dynIndices){
        m_dynIndices.swap(m_dynIndexScratch);
        bindVao(m_dynVao);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,total*sizeof(uint32_t),m_dynIndices.data(),GL_STREAM_DRAW);
    }
}

void Renderer::drawDynamic(int which){
    if (!m_dynVao || m_debug == 12) return;
    const bool allowDiscard = (which == 1) || m_debug == 8 || m_debug == 9;
    useSurface(allowDiscard);
    bindVao(m_dynVao);
    { M4 id; glUniformMatrix4fv(m_surf->U.m, 1, false, id.m); }                  // the mesh is built in world space
    for (auto& b : m_dynBuckets){
        if (b.range != which) continue;
        applyMaterial(b.mat,which == 1);
        if (b.indexed) glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,(void*)((size_t)b.start*sizeof(uint32_t)));
        else glDrawArrays(GL_TRIANGLES,b.start,b.count);
        ++m_frameStats.drawCalls; ++m_frameStats.dynamicDraws;
        m_frameStats.triangles += b.count / 3;
    }
}

void Renderer::PixelRect::include(PixelRect b){
    if (b.empty()) return;
    if (empty()){ *this=b; return; }
    x0=std::min(x0,b.x0); y0=std::min(y0,b.y0);
    x1=std::max(x1,b.x1); y1=std::max(y1,b.y1);
}

Renderer::PixelRect Renderer::dynamicShadowRect(const M4& vp,const Frustum& frustum) const {
    PixelRect rect;
    const float size=(float)m_shadowSize;
    for (const Chunk& chunk : m_dynShadowBounds){
        const Bounds& b = chunk.bounds;
        if (!frustum.intersects(b)) continue;
        float x0=1.f,y0=1.f,x1=-1.f,y1=-1.f;
        for (int i=0;i<8;++i){
            const V3 p{i&1 ? b.hi.x : b.lo.x,i&2 ? b.hi.y : b.lo.y,i&4 ? b.hi.z : b.lo.z};
            const float w=vp.m[3]*p.x+vp.m[7]*p.y+vp.m[11]*p.z+vp.m[15];
            if (w<.001f) return {0,0,m_shadowSize,m_shadowSize};  // crosses the light's eye plane
            const V3 q=vp.point(p);
            const float x=q.x/w,y=q.y/w;
            x0=std::min(x0,x); y0=std::min(y0,y);
            x1=std::max(x1,x); y1=std::max(y1,y);
        }
        auto pixel=[&](float ndc){ return (clampf(ndc,-1.f,1.f)*.5f+.5f)*size; };
        rect.include({std::max(0,(int)std::floor(pixel(x0))-1),std::max(0,(int)std::floor(pixel(y0))-1),
                      std::min(m_shadowSize,(int)std::ceil(pixel(x1))+1),std::min(m_shadowSize,(int)std::ceil(pixel(y1))+1)});
    }
    return rect;
}

void Renderer::draw(const Camera& cam, const MeshBuilder& dynamic, const DynRanges& r, float time, const Grade& g, const std::function<bool(int)>& furnitureVisible){
    if (m_w <= 0) return;
    const auto drawStart = std::chrono::steady_clock::now();
    ++m_frameId;
    resetDrawState();
    m_shadowStats = {};
    m_frameStats = {};
    const float zn = 0.05f, zf = 320.f;
    M4 view = M4::lookAt(cam.pos, cam.at, V3(0, 1, 0));
    M4 proj = M4::perspective(cam.fov, (float)m_w / (float)m_h, zn, zf);
    M4 vp = M4::mul(proj, view);
    const Frustum cameraFrustum(vp);
    const bool reflections = g.reflections && pReflection && (m_debug == 0 || m_debug == 19) &&
        std::any_of(m_reflectors.begin(),m_reflectors.end(),[&](const Bounds& b){ return cameraFrustum.intersects(b); });
    m_frameStats.reflections = reflections;
    m_frame.view = view; m_frame.vp = vp; m_frame.time = time; m_frame.cam = cam; m_frame.g = g; m_frame.reflections = reflections;
    buildLights(cameraFrustum);
    const int shadowMask = m_frame.shadowMask;
    if (m_debug != 12) uploadDynamic(dynamic, r, shadowMask != 0);
    // ---- shadow maps
    if (shadowMask){
        glUseProgram(pDepth);
        ++m_frameStats.progSwitches;
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
        glViewport(0, 0, m_shadowSize, m_shadowSize);
        M4 id;
        for (const Shadow& s : m_shadows){
            if (s.slot < 0 || !(shadowMask & (1 << s.slot))) continue;
            Frustum casterFrustum(s.lvp);
            const PixelRect dynamicRect = m_debug != 12 ? dynamicShadowRect(s.lvp,casterFrustum) : PixelRect{};
            ShadowCache& cache = m_shadowCache[s.slot];
            const bool rebuild = !cache.valid || std::memcmp(cache.lvp.m,s.lvp.m,sizeof(s.lvp.m)) != 0;
            if (rebuild){
                if (!cache.fbo){
                    glGenFramebuffers(1,&cache.fbo); glGenRenderbuffers(1,&cache.depth);
                    glBindRenderbuffer(GL_RENDERBUFFER,cache.depth);
                    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,m_shadowSize,m_shadowSize);
                    glBindFramebuffer(GL_FRAMEBUFFER,cache.fbo);
                    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,cache.depth);
                    constexpr GLenum none = GL_NONE;
                    glDrawBuffers(1,&none); glReadBuffer(GL_NONE);
                } else glBindFramebuffer(GL_FRAMEBUFFER,cache.fbo);
                glClear(GL_DEPTH_BUFFER_BIT);
                glUniformMatrix4fv(UD.lvp,1,false,s.lvp.m);
                glUniformMatrix4fv(UD.m,1,false,id.m);
                for (const Batch& b : m_static) if (b.cast) drawChunks(b.buf.vao,b.chunks,casterFrustum,true);
                drawDetailShadows(casterFrustum);
                drawFurniture(-1,casterFrustum,nullptr);
                cache.lvp = s.lvp;
                cache.valid = true;
            } else ++m_shadowStats.reused;
            PixelRect dirty;
            if (rebuild){
                dirty = {0,0,m_shadowSize,m_shadowSize};
            } else if (m_dynShadowDirty || dynamicRect != cache.dynamicRect){
                dirty = cache.dynamicRect;
                dirty.include(dynamicRect);
            }
            if (dirty.empty()) continue;
            // Restore the static depth only under the old and new caster footprints.
            glBindFramebuffer(GL_READ_FRAMEBUFFER,cache.fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,m_shadowFbo[s.slot]);
            glBlitFramebuffer(dirty.x0,dirty.y0,dirty.x1,dirty.y1,dirty.x0,dirty.y0,dirty.x1,dirty.y1,GL_DEPTH_BUFFER_BIT,GL_NEAREST);
            ++m_shadowStats.layers;
            if (!dynamicRect.empty()){
                glUniformMatrix4fv(UD.lvp,1,false,s.lvp.m);
                glUniformMatrix4fv(UD.m,1,false,id.m);
                drawChunks(m_dynVao,m_dynShadowBounds,casterFrustum,true);
            }
            cache.dynamicRect = dynamicRect;
        }
    }
    // ---- the scene
    glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
    constexpr GLenum colors[] = {GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
    if (reflections) glDrawBuffers(2,colors);
    glViewport(0, 0, m_w, m_h);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glClearColor(0.f, m_debug == 11 ? 0.5f : 0.f, 0.f, reflections ? 0.f : 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    std::memset(m_frame.lvp, 0, sizeof m_frame.lvp);
    for (int i = 0; i < 4; ++i){ m_frame.bc[i] = 0.0015f; m_frame.bs[i] = 0.005f; }
    for (const Shadow& s : m_shadows){
        if (s.slot < 0 || !(shadowMask & (1 << s.slot))) continue;
        std::copy_n(s.lvp.m, 16, m_frame.lvp + s.slot*16); m_frame.bc[s.slot] = s.biasC; m_frame.bs[s.slot] = s.biasS;
    }
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D_ARRAY, m_shadowTex);
    bindTex(4, m_probeTex ? m_probeTex : m_flatGrey);
    bindTex(5, m_env);
    useSurface(m_debug == 8 || m_debug == 9);
    if (m_debug != 15){
        drawStatic(0,cameraFrustum,reflections);
        drawFurniture(0,cameraFrustum,furnitureVisible);
        drawDetails(cameraFrustum,cam.pos);
        drawDynamic(0); drawDynamic(1);
    }
    if (reflections) glDrawBuffers(1,colors);  // sky and translucent objects do not write the opaque mask

    // Shade the sky only where the opaque scene and the foliage leave holes.
    glDepthMask(GL_FALSE);
    if (m_debug != 15) drawStatic(2, cameraFrustum);
    glEnable(GL_BLEND);
    if (m_debug != 15){
        drawStatic(1,cameraFrustum); drawDynamic(2); drawDynamic(3);
        // Imported glass blends by opacity, not by the last additive sprite's state.
        useSurface(m_debug == 8 || m_debug == 9);
        setBlendAdditive(false);
        m_surf->U.additive.set(0);
        drawFurniture(1,cameraFrustum,furnitureVisible);
    }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    // ---- half-resolution effects
    int hw = std::max(1, m_w/2), hh = std::max(1, m_h/2);
    if (reflections){
        glBindFramebuffer(GL_FRAMEBUFFER,m_fboReflection); glViewport(0,0,hw,hh);
        glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glUseProgram(pReflection);
        ++m_frameStats.progSwitches;
        glUniform2f(UTrace.res,(float)hw,(float)hh); glUniform2f(UTrace.proj,proj.m[0],proj.m[5]);
        glUniform2f(UTrace.planes,zn*zf/(zf-zn),zf/(zf-zn)); glUniform1f(UTrace.enc,m_hdr ? 0.f : 1.f);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,m_texC);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,m_texD);
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,m_texReflector);
        glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES,0,3);
        ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    }
    float shaftsGain = g.shafts;
    if (g.shafts > 0.001f && m_debug < 9){
        float lp[16] = {}, lc[12] = {};
        int used = 0;
        for (auto* L : m_lightOrder){
            if (used >= 4) break;
            if (L->directional || L->radius <= 0.f || L->intensity <= 0.01f) continue;
            float w = vp.m[3]*L->pos.x + vp.m[7]*L->pos.y + vp.m[11]*L->pos.z + vp.m[15];
            if (w <= 0.01f) continue;
            float cx = vp.m[0]*L->pos.x + vp.m[4]*L->pos.y + vp.m[8]*L->pos.z + vp.m[12];
            float cy = vp.m[1]*L->pos.x + vp.m[5]*L->pos.y + vp.m[9]*L->pos.z + vp.m[13];
            float sx = cx/w*0.5f + 0.5f, sy = cy/w*0.5f + 0.5f;
            if (sx < -0.35f || sx > 1.35f || sy < -0.35f || sy > 1.35f) continue;
            float cz = vp.m[2]*L->pos.x + vp.m[6]*L->pos.y + vp.m[10]*L->pos.z + vp.m[14];
            lp[used*4] = sx; lp[used*4+1] = sy; lp[used*4+2] = cz/w*0.5f + 0.5f; lp[used*4+3] = 1.f;
            float k = std::min(L->intensity, 4.f) / 4.f;
            lc[used*3] = L->col.x * k; lc[used*3+1] = L->col.y * k; lc[used*3+2] = L->col.z * k;
            used++;
        }
        m_frameStats.shaftLights = used;
        if (used > 0){
            glBindFramebuffer(GL_FRAMEBUFFER, m_fboHalf); glViewport(0, 0, hw, hh);
            glUseProgram(pShaft);
            ++m_frameStats.progSwitches;
            glUniform2f(UShaft.res, (float)hw, (float)hh);
            glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
            glUniform4fv(UShaft.l, 4, lp); glUniform3fv(UShaft.lc, 4, lc); glUniform1f(UShaft.gain, 0.014f * g.shafts);
            glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texD);
            glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
            ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
        } else {
            shaftsGain = 0.f;
            if (m_debug == 4 || m_debug == 17){
                glBindFramebuffer(GL_FRAMEBUFFER, m_fboHalf);
                glClearColor(0.f, 0.f, 0.f, 1.f);
                glClear(GL_COLOR_BUFFER_BIT);
            }
        }
    }
    // ---- screen-space occlusion (half resolution) and its blur
    if (m_debug == 10){ glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, m_w, m_h); glUseProgram(pPost);
        glUniform1i(UP.reflections,0);
        glUniform1f(UP.shafts, 0.f); glUniform1f(UP.bloom, 0.f); glUniform1f(UP.aoStrength, 0.f); glUniform1f(UP.kuwahara, 0.f); glUniform1f(UP.grain, 0.f);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texC); glDisable(GL_DEPTH_TEST); glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3); glDepthMask(GL_TRUE);
        ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
        m_frameStats.cpuDrawMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - drawStart).count();
        return; }
    if (g.aoStrength > 0.001f){                                           // (a lite frame skips the occlusion and the bloom outright)
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboAo[0]); glViewport(0, 0, hw, hh);
    glUseProgram(pSsao); ++m_frameStats.progSwitches;
    glUniform2f(UAo.res, (float)hw, (float)hh);
    glUniformMatrix4fv(UAo.proj, 1, false, proj.m);
    glUniform1f(UAo.radius, 0.35f);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texD);
    glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
    ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    for (int i = 0; i < 2; i++){
        int src = i, dst = 1 - i;
        glBindFramebuffer(GL_FRAMEBUFFER, m_fboAo[dst]); glViewport(0, 0, hw, hh);
        glUseProgram(pAoBlur); ++m_frameStats.progSwitches;
        glUniform2f(UAoBlur.res, (float)hw, (float)hh);
        glUniform2f(UAoBlur.dir, i == 0 ? 1.f : 0.f, i == 0 ? 0.f : 1.f);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texAo[src]);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_texD);
        glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
        ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    }
    }
    // ---- bloom: a bright pass at half resolution, then two Gaussian rounds
    if (g.bloom > 0.001f){
    glBindFramebuffer(GL_FRAMEBUFFER, m_fboBloom[0]); glViewport(0, 0, hw, hh);
    glUseProgram(pBright); ++m_frameStats.progSwitches;
    glUniform2f(UBright.res, (float)hw, (float)hh); glUniform1f(UBright.enc, m_hdr ? 0.f : 1.f);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texC);
    glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
    ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    for (int it = 0; it < 2; it++) for (int axis = 0; axis < 2; axis++){
        int src = (it*2 + axis) % 2 == 0 ? 0 : 1, dst = 1 - src;
        glBindFramebuffer(GL_FRAMEBUFFER, m_fboBloom[dst]); glViewport(0, 0, hw, hh);
        glUseProgram(pBlur); ++m_frameStats.progSwitches;
        glUniform2f(UBlur.res, (float)hw, (float)hh);
        float step = it == 0 ? 1.f : 2.5f;
        glUniform2f(UBlur.dir, axis == 0 ? step/(float)hw : 0.f, axis == 1 ? step/(float)hh : 0.f);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texBloom[src]);
        glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
        ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    }
    }
    // ---- the composite
    glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, m_w, m_h);
    glUseProgram(pPost); ++m_frameStats.progSwitches;
    glUniform2f(UP.res, (float)m_w, (float)m_h); glUniform1f(UP.time, time);
    glUniform1f(UP.exposure, g.exposure); glUniform1f(UP.bloom, g.bloom); glUniform1f(UP.kuwahara, g.kuwahara); glUniform1f(UP.grain, g.grain);
    glUniform1i(UP.debug, m_debug); glUniform1f(UP.zn, zn); glUniform1f(UP.zf, zf); glUniform1f(UP.enc, m_hdr ? 0.f : 1.f); glUniform1f(UP.aoStrength, g.aoStrength); glUniform1f(UP.shafts, shaftsGain);
    glUniform1i(UP.reflections,reflections);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, m_texC);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, m_texD);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, m_texBloom[0]);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D, m_texV);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, m_texAo[0]);
    glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D,reflections ? m_texReflector : m_flatBlack);
    glActiveTexture(GL_TEXTURE6); glBindTexture(GL_TEXTURE_2D,reflections ? m_texReflection : m_flatBlack);
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
    glBindVertexArray(m_vaoEmpty); glDrawArrays(GL_TRIANGLES, 0, 3);
    ++m_frameStats.drawCalls; ++m_frameStats.postDraws;
    glDepthMask(GL_TRUE); glActiveTexture(GL_TEXTURE0);
    m_frameStats.cpuDrawMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - drawStart).count();
}
