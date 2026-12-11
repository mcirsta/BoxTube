# Hands mpv and libplacebo the prebuilt static shaderc and SPIRV-Cross from scripts/build-shaders-win.cmd,
# under the dependency names they ask for. Used because the Windows build has no pkg-config.
project('bt-shaders', 'c', 'cpp', version: '2026.5')
cc = meson.get_compiler('c')
# Default: build/third_party/shaders-x64 of the BoxTube tree that holds third_party/mpv-0.42.0.
prefix = get_option('prefix_dir')
if prefix == ''
  prefix = meson.global_source_root() / '..' / '..' / 'build' / 'third_party' / 'shaders-x64'
endif
libdir = prefix / 'lib'
inc = ['-I' + (prefix / 'include')]
shaderc_dep = declare_dependency(version: '2026.5', compile_args: inc,
  dependencies: cc.find_library('shaderc_combined', dirs: libdir))
spvc_dep = declare_dependency(version: '0.68.0', compile_args: inc + ['-I' + (prefix / 'include' / 'spirv_cross')],
  dependencies: [cc.find_library('spirv-cross-c', dirs: libdir), cc.find_library('spirv-cross-hlsl', dirs: libdir),
                 cc.find_library('spirv-cross-glsl', dirs: libdir), cc.find_library('spirv-cross-core', dirs: libdir)])
