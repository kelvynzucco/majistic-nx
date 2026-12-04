#!/usr/bin/env python3
"""majistic-nx (Issue #1): verify tools/deko3d_glsl_opt.py pass_majin_foliage_alpha across modes and game shaders.
Run: python tools/tests/majin_foliage_alpha_check.py (prints "0 failures")."""
import importlib.util
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

EXPECTED_11 = {
    'ps_1BCDFBCA37D7AE71.glsl',
    'ps_35F00BC8C9A46795.glsl',
    'ps_38AAD5D7F99FF12A.glsl',
    'ps_49DA03150F773B8F.glsl',
    'ps_516FC47D3FEA76AE.glsl',
    'ps_8CB227A168BDEF26.glsl',
    'ps_93C633F5C5C8578D.glsl',
    'ps_D8140E0B2E55E550.glsl',
    'ps_DBF0EF3F288A42BA.glsl',
    'ps_E4A728563C366BB8.glsl',
    'ps_F3FC031EAEC1A202.glsl',
}

spec = importlib.util.spec_from_file_location('glslopt', os.path.join(HERE, '..', 'deko3d_glsl_opt.py'))
opt = importlib.util.module_from_spec(spec)
spec.loader.exec_module(opt)

SAMPLE_DISCARD = (
    '#version 460\n'
    'void main()\n{\n'
    '    vec4 _330 = mix(mix(mix(vec4(8.0, 12.0, 9.0, 5.0), vec4(16.0, 4.0, 1.0, 13.0), '
    'equal(_318.yyyy, vec4(0.0))), vec4(14.0, 2.0, 3.0, 15.0), equal(_320.zzzz, vec4(0.0))).zxyw, '
    'vec4(11.0, 6.0, 10.0, 7.0), equal(_320.yyyy, vec4(0.0)));\n'
    '    if (0.0 > ((_309.w * 16.0) - ((_320.x == 0.0) ? _330.y : ((_320.w == 0.0) ? _330.z : '
    '((_318.x == 0.0) ? _330.x : _330.w)))))\n'
    '    {\n'
    '        discard;\n'
    '    }\n'
    '}\n'
)

SAMPLE_FLAG = (
    '#version 460\n'
    'void main()\n{\n'
    '    vec4 _375 = mix(mix(mix(vec4(8.0, 12.0, 9.0, 5.0), vec4(16.0, 4.0, 1.0, 13.0), '
    'equal(_351.yyyy, vec4(0.0))), vec4(14.0, 2.0, 3.0, 15.0), equal(_355.zzzz, vec4(0.0))).xzyw, '
    'vec4(6.0, 11.0, 10.0, 7.0), equal(_355.yyyy, vec4(0.0)));\n'
    '    float _400 = float(((_325.w * 16.0) - ((_355.x == 0.0) ? _375.x : ((_355.w == 0.0) ? '
    '_375.z : ((_350.x == 0.0) ? _375.y : _375.w)))) > 0.0);\n'
    '    if (0.0 > _400)\n    {\n        discard;\n    }\n'
    '}\n'
)

SAMPLE_NON_BAYER = (
    '#version 460\n'
    'void main()\n{\n'
    '    vec4 _330 = vec4(1.0, 2.0, 3.0, 4.0);\n'
    '    if (0.0 > (_309.w - ((_320.x == 0.0) ? _330.y : ((_320.w == 0.0) ? _330.z : '
    '((_318.x == 0.0) ? _330.x : _330.w)))))\n'
    '    {\n'
    '        discard;\n'
    '    }\n'
    '}\n'
)

fails = 0


def check(what, ok):
    global fails
    if not ok:
        fails += 1
        print('FAIL', what)


out_solid, n_solid = opt.majin_foliage_alpha_rewrite(SAMPLE_DISCARD, 'solid')
check('solid discard count == 1', n_solid == 1)
check('solid discard replaces with 8.0', 'if (0.0 > ((_309.w * 16.0) - 8.0))' in out_solid)

out_flag, n_flag = opt.majin_foliage_alpha_rewrite(SAMPLE_FLAG, 'solid')
check('solid flag count == 1', n_flag == 1)
check('solid flag replaces with 8.0', 'float _400 = float(((_325.w * 16.0) - 8.0) > 0.0);' in out_flag)

out_lush, n_lush = opt.majin_foliage_alpha_rewrite(SAMPLE_DISCARD, 'lush')
check('lush count == 1', n_lush == 1)
check('lush replaces with 4.0', 'if (0.0 > ((_309.w * 16.0) - 4.0))' in out_lush)

out_smooth, n_smooth = opt.majin_foliage_alpha_rewrite(SAMPLE_DISCARD, 'smooth')
check('smooth count == 1', n_smooth == 1)
check('smooth scales bayer by 0.75', '* 0.75)))' in out_smooth)

out_orig, n_orig = opt.majin_foliage_alpha_rewrite(SAMPLE_DISCARD, 'original')
check('original unchanged', n_orig == 0 and out_orig == SAMPLE_DISCARD)

out_non, n_non = opt.majin_foliage_alpha_rewrite(SAMPLE_NON_BAYER, 'solid')
check('non-bayer untouched', n_non == 0 and out_non == SAMPLE_NON_BAYER)

glsl_dir = os.path.join(ROOT, 'out', 'deko3d_shaders', 'glsl')
if os.path.isdir(glsl_dir):
    matched = set()
    for name in sorted(os.listdir(glsl_dir)):
        if not name.endswith('.glsl'):
            continue
        text = open(os.path.join(glsl_dir, name), encoding='utf-8').read()
        _, n = opt.majin_foliage_alpha_rewrite(text, 'solid')
        if n:
            check(f'{name}: single replacement', n == 1)
            matched.add(name)
    check(f'exact 11 game shaders matched (got {len(matched)})', matched == EXPECTED_11)

print(f'{fails} failures')
raise SystemExit(1 if fails else 0)
