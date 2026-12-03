"""Blender: -b prop.blend --python-exit-code 1 --python export_prop.py -- /path/to/assets_src/models/name"""
import argparse
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile

import bpy


def export(target):
    if not re.fullmatch(r'[A-Za-z0-9_-]+', target.name):
        raise ValueError('model directory name must be letters, digits, underscores or dashes')
    if target.exists() and not target.is_dir():
        raise ValueError(f'{target}: expected a model directory')
    if target.exists():
        raise ValueError(f'{target}: export into a new directory, then replace the previous generated bundle')
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == 'MESH' and obj.visible_get()]
    if not meshes or any(not obj.data.uv_layers for obj in meshes):
        raise ValueError('the scene needs visible meshes with UV maps')
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as temp:
        staging = Path(temp) / target.name
        staging.mkdir()
        gltf = staging / f'{target.name}_1k.gltf'
        result = bpy.ops.export_scene.gltf(
            filepath=str(gltf), export_format='GLTF_SEPARATE', export_texture_dir='textures',
            use_visible=True, use_active_scene=True, export_apply=True, export_normals=True,
            export_texcoords=True, export_animations=False, export_skins=False,
            export_morph=False, export_draco_mesh_compression_enable=False,
        )
        if 'FINISHED' not in result:
            raise ValueError('Blender did not finish glTF export')
        model = json.loads(gltf.read_text(encoding='utf-8'))
        if len(model['buffers']) != 1 or model.get('extensionsRequired'):
            raise ValueError('expected one uncompressed buffer and no required extensions')
        for item in model['buffers'] + model.get('images', []):
            name = item.get('uri', '')
            if not re.fullmatch(r'(?:textures/)?[A-Za-z0-9._-]+\.(?:bin|png|jpe?g)', name, re.I) or not (staging / name).is_file():
                raise ValueError(f'{name!r}: use external textures named with letters, digits, dashes or underscores')
        triangles = 0
        for mesh in model['meshes']:
            for primitive in mesh['primitives']:
                attrs = primitive['attributes']
                if primitive.get('mode', 4) != 4 or not {'POSITION', 'NORMAL', 'TEXCOORD_0'} <= attrs.keys():
                    raise ValueError('every primitive must contain triangles, normals and UVs')
                if any(model['accessors'][i].get('byteOffset', 0) for i in [*attrs.values(), primitive.get('indices', attrs['POSITION'])]):
                    raise ValueError('interleaved accessors are not supported')
                triangles += model['accessors'][primitive.get('indices', attrs['POSITION'])]['count'] // 3
        size = sum(path.stat().st_size for path in staging.rglob('*') if path.is_file())
        shutil.move(staging, target)
    print(f'{target}: {triangles:,} triangles, {size:,} bytes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('target', type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
    export(args.target.resolve())


if __name__ == '__main__':
    main()
