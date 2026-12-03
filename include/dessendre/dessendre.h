// dessendre.h — the whole engine without GL: math and mesh building, textures, materials, glTF, content,
// the light baker, and the world contract. A world includes this (and only this); the GL side (render.h,
// gltf_gl.h) is the runtime's business. Native tools (the bake, the lint) include this too.
#pragma once
#include "../../src/eng.h"
#include "../../src/tex.h"
#include "../../src/json.h"
#include "../../src/scene.h"
#include "../../src/gltf.h"
#include "../../src/material.h"
#include "../../src/content.h"
#include "../../src/bake.h"
#include "../../src/world.h"
