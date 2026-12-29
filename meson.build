project('kaos-reactor', 'cpp',
  version : '0.0.5',
  license : 'GPL-3.0-or-later',
  meson_version : '>=1.1',
  default_options : ['cpp_std=c++20', 'warning_level=2'])

qt6         = import('qt6')
fs          = import('fs')
qt6_dep     = dependency('qt6', modules : ['Core', 'Widgets', 'Gui', 'Concurrent', 'Multimedia', 'Network'],
                         version : '>=6.9')
nlohmann_json_dep = dependency('nlohmann_json')
sndfile_dep    = dependency('sndfile')
fftw3f_dep     = dependency('fftw3f')
zlib_dep       = dependency('zlib')      # .spz versions 1-3 are gzip streams
zstd_dep       = dependency('libzstd')   # .spz version 4 (zstd, used under its BSD licence)
avcodec_dep    = dependency('libavcodec')
avformat_dep   = dependency('libavformat')
avutil_dep     = dependency('libavutil')
swscale_dep    = dependency('libswscale')
swresample_dep = dependency('libswresample')

# ── Model Depth: ONNX Runtime, loaded at run time ─────────────────────────────
# Only the headers are used at build time; the library is opened with dlopen /
# LoadLibrary, so a user-installed GPU-enabled ONNX Runtime is used when present
# (onnx_runtime.h). Without a system ONNX Runtime, Microsoft's CPU-only release
# is downloaded (pinned, with its sha256) and installed with kaos-reactor:
# <prefix>/lib/kaos-reactor/libonnxruntime.so.1, or onnxruntime.dll next to the
# executable. Release builds force that fallback (--force-fallback-for).
ort_wrap  = host_machine.system() == 'windows' ? 'onnxruntime-windows' : 'onnxruntime-linux'
ort_dep   = dependency('libonnxruntime',
                       fallback : [ort_wrap, 'onnxruntime_dep'],
                       default_options : ['install_lib=true'])
ort_deps  = [ort_dep.partial_dependency(compile_args : true, includes : true)]
ort_args  = []
if ort_dep.type_name() == 'internal'
  # The subproject installs the library (install_lib); run from the build
  # tree, it is found in the subproject.
  ort_sub = subproject(ort_wrap)
  ort_args += '-DKAOS_ORT_DEV_CPU_DIR="' + ort_sub.get_variable('lib_dir') + '"'
endif
if get_option('depth_gpu') == 'cuda'
  # Development only: never installed (see meson.options).
  ort_gpu = subproject('onnxruntime-gpu-linux')
  ort_args += '-DKAOS_ORT_DEV_GPU_DIR="' + ort_gpu.get_variable('lib_dir') + '"'
endif

inc           = include_directories('.')
third_party_inc = include_directories('third_party')

# RHI headers live in a versioned subdirectory not exported by the default Qt6Gui
# include path.  Derive it from pkg-config (distro Qt) or qmake (aqtinstall).
_qt_inc = run_command('pkg-config', '--variable=includedir', 'Qt6Core', check : false).stdout().strip()
if _qt_inc == ''
  _r = run_command('qmake6', '-query', 'QT_INSTALL_HEADERS', check : false)
  if _r.returncode() != 0
    _r = run_command('qmake', '-query', 'QT_INSTALL_HEADERS', check : true)
  endif
  _qt_inc = _r.stdout().strip()
endif
_qt_ver = qt6_dep.version()
rhi_inc = include_directories(_qt_inc / 'QtGui' / _qt_ver / 'QtGui')

# ── GLSL → QSB (Qt shader bundle) ────────────────────────────────────────────
# Qt's host-tool dir (rcc, qsb, etc.) is not always in PATH.
# Build a list of candidate directories from all known pkg-config variables.
_qt_tool_dirs = []
foreach _var : ['host_bins', 'bindir', 'libexecdir', 'host_libexecs']
  _d = run_command('pkg-config', '--variable=' + _var, 'Qt6Core',
                   check : false).stdout().strip()
  if _d != ''
    _qt_tool_dirs += [_d]
  endif
endforeach

_qsb_candidates = []
_rcc_candidates = []
foreach _dir : _qt_tool_dirs
  _qsb_candidates += [_dir / 'qsb', _dir / 'qsb6']
  _rcc_candidates += [_dir / 'rcc', _dir / 'rcc6']
endforeach
_qsb_candidates += ['qsb6', 'qsb']
_rcc_candidates += ['rcc6', 'rcc']

qsb = find_program(_qsb_candidates, required : true)
rcc = find_program(_rcc_candidates, required : true)

vert_qsb = custom_target('image_vert_qsb',
  input   : 'shaders/image.vert',
  output  : 'image.vert.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

frag_qsb = custom_target('image_frag_qsb',
  input   : 'shaders/image.frag',
  output  : 'image.frag.qsb',
  depend_files : files('shaders/depth_frame.glsl'),
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

hud_qsb = custom_target('hud_frag_qsb',
  input   : 'shaders/hud.frag',
  output  : 'hud.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

composite_qsb = custom_target('composite_frag_qsb',
  input   : 'shaders/composite.frag',
  output  : 'composite.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

pbr_vert_qsb = custom_target('pbr_vert_qsb',
  input   : 'shaders/pbr.vert',
  output  : 'pbr.vert.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

pbr_frag_qsb = custom_target('pbr_frag_qsb',
  input   : 'shaders/pbr.frag',
  output  : 'pbr.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

particle_comp_qsb = custom_target('particle_comp_qsb',
  input   : 'shaders/particle_update.comp',
  output  : 'particle_update.comp.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

particle_vert_qsb = custom_target('particle_vert_qsb',
  input   : 'shaders/particle.vert',
  output  : 'particle.vert.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

particle_frag_qsb = custom_target('particle_frag_qsb',
  input   : 'shaders/particle.frag',
  output  : 'particle.frag.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

# ── PBF liquid solver compute passes ────────────────────────────────────────
fluid_comp_targets = []
foreach _name : ['fluid_predict', 'fluid_grid_clear', 'fluid_grid_insert',
                 'fluid_density', 'fluid_correct', 'fluid_apply', 'fluid_finalize']
  fluid_comp_targets += custom_target(_name + '_qsb',
    input   : 'shaders' / (_name + '.comp'),
    output  : _name + '.comp.qsb',
    command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

# ── Screen-space fluid surface shaders ──────────────────────────────────────
fluid_srf_depth_vert_qsb = custom_target('fluid_depth_vert_qsb',
  input   : 'shaders/fluid_depth.vert',
  output  : 'fluid_depth.vert.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
fluid_srf_depth_frag_qsb = custom_target('fluid_depth_frag_qsb',
  input   : 'shaders/fluid_depth.frag',
  output  : 'fluid_depth.frag.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
fluid_srf_blur_frag_qsb = custom_target('fluid_blur_frag_qsb',
  input   : 'shaders/fluid_blur.frag',
  output  : 'fluid_blur.frag.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
fluid_srf_surface_frag_qsb = custom_target('fluid_surface_frag_qsb',
  input   : 'shaders/fluid_surface.frag',
  output  : 'fluid_surface.frag.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
fluid_srf_billboard_frag_qsb = custom_target('fluid_billboard_frag_qsb',
  input   : 'shaders/fluid_billboard.frag',
  output  : 'fluid_billboard.frag.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
fluid_srf_targets = [fluid_srf_depth_vert_qsb, fluid_srf_depth_frag_qsb,
                     fluid_srf_blur_frag_qsb, fluid_srf_surface_frag_qsb,
                     fluid_srf_billboard_frag_qsb]

# ── Frustum wireframe + back-image shaders ───────────────────────────────────
frustum_line_vert_qsb = custom_target('frustum_line_vert_qsb',
  input   : 'shaders/frustum_line.vert',
  output  : 'frustum_line.vert.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
frustum_line_frag_qsb = custom_target('frustum_line_frag_qsb',
  input   : 'shaders/frustum_line.frag',
  output  : 'frustum_line.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)
frustum_image_vert_qsb = custom_target('frustum_image_vert_qsb',
  input   : 'shaders/frustum_image.vert',
  output  : 'frustum_image.vert.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)
frustum_image_frag_qsb = custom_target('frustum_image_frag_qsb',
  input   : 'shaders/frustum_image.frag',
  output  : 'frustum_image.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)
frustum_targets = [frustum_line_vert_qsb, frustum_line_frag_qsb,
                   frustum_image_vert_qsb, frustum_image_frag_qsb]

raytrace_comp_qsb = custom_target('raytrace_comp_qsb',
  input   : 'shaders/raytrace.comp',
  output  : 'raytrace.comp.qsb',
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

rt_blit_frag_qsb = custom_target('rt_blit_frag_qsb',
  input   : 'shaders/rt_blit.frag',
  output  : 'rt_blit.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

# ── Voronoi JFA compute passes ──────────────────────────────────────────────
voronoi_comp_targets = []
foreach _name : ['voronoi_clear', 'voronoi_seed', 'voronoi_jfa']
  voronoi_comp_targets += custom_target(_name + '_qsb',
    input   : 'shaders' / (_name + '.comp'),
    output  : _name + '.comp.qsb',
    command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

# ── Stained glass: smoke simulation + light shafts ──────────────────────────
glass_targets = []
foreach _name : ['smoke_curl.comp', 'smoke_force.comp', 'smoke_divergence.comp',
                 'smoke_jacobi.comp', 'smoke_project.comp', 'smoke_advect.comp',
                 'smoke_correct.comp', 'smoke_emit.comp', 'smoke_shadow.comp',
                 'glass_transmit.frag', 'glass_rays.frag', 'glass_composite.frag']
  glass_targets += custom_target(_name.underscorify() + '_qsb',
    input   : 'shaders' / _name,
    output  : _name + '.qsb',
    depend_files : files('shaders/glass_common.glsl'),
    command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

camera_shake_qsb = custom_target('camera_shake_frag_qsb',
  input   : 'shaders/camera_shake.frag',
  output  : 'camera_shake.frag.qsb',
  command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
)

watercolor_targets = []
foreach _name : ['watercolor_seed', 'watercolor_flow', 'watercolor_paper']
  watercolor_targets += custom_target(_name + '_qsb',
    input   : 'shaders' / (_name + '.frag'),
    output  : _name + '.frag.qsb',
    depend_files : files('shaders/watercolor_common.glsl'),
    command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

datamosh_targets = []
foreach _name : ['datamosh_import', 'datamosh_motion', 'datamosh_decode', 'datamosh_out']
  datamosh_targets += custom_target(_name + '_qsb',
    input   : 'shaders' / (_name + '.frag'),
    output  : _name + '.frag.qsb',
    depend_files : files('shaders/datamosh_common.glsl'),
    command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

pixel_sort_targets = []
foreach _name : ['pixel_sort_import', 'pixel_sort_out', 'slit_scan_import', 'slit_scan_out']
  pixel_sort_targets += custom_target(_name + '_qsb',
    input   : 'shaders' / (_name + '.frag'),
    output  : _name + '.frag.qsb',
    depend_files : files('shaders/pixel_sort_common.glsl', 'shaders/slit_scan_common.glsl',
                         'shaders/depth_frame.glsl'),
    command : [qsb, '--glsl', '300 es,330', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach
pixel_sort_targets += custom_target('pixel_sort_comp_qsb',
  input   : 'shaders/pixel_sort.comp',
  output  : 'pixel_sort.comp.qsb',
  depend_files : files('shaders/pixel_sort_common.glsl'),
  command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
)

branches_targets = []
foreach _name : ['branches.comp', 'branches.vert', 'branches.frag']
  branches_targets += custom_target(_name.underscorify() + '_qsb',
    input   : 'shaders' / _name,
    output  : _name + '.qsb',
    command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

# ── Gaussian splats: projection, radix sort, drawing ─────────────────────────
splat_targets = []
foreach _name : ['splat_preprocess.comp', 'splat_sort_hist.comp', 'splat_sort_scan.comp',
                 'splat_sort_scatter.comp', 'splat.vert', 'splat.frag', 'splat_depth.frag']
  splat_targets += custom_target(_name.underscorify() + '_qsb',
    input   : 'shaders' / _name,
    output  : _name + '.qsb',
    depend_files : files('shaders/splat_common.glsl', 'shaders/splat_sort_common.glsl'),
    command : [qsb, '--glsl', '310 es,430', '-o', '@OUTPUT@', '@INPUT@'],
  )
endforeach

# Copy the QRC into the build directory so rcc resolves the .qsb references
# relative to the same directory where the generated shader bundles land.
shader_qrc = configure_file(
  input  : 'shaders/shaders.qrc',
  output : 'shaders.qrc',
  copy   : true,
)

shader_res = custom_target('shader_resources',
  input   : shader_qrc,
  output  : 'qrc_shaders.cpp',
  command : [rcc, '@INPUT@', '--name', 'shaders', '-o', '@OUTPUT@'],
  depends : [vert_qsb, frag_qsb, composite_qsb, pbr_vert_qsb, pbr_frag_qsb,
             particle_comp_qsb, particle_vert_qsb, particle_frag_qsb,
             raytrace_comp_qsb, rt_blit_frag_qsb, camera_shake_qsb, hud_qsb]
            + fluid_comp_targets + fluid_srf_targets + frustum_targets
            + voronoi_comp_targets + glass_targets + watercolor_targets + datamosh_targets
            + pixel_sort_targets
            + branches_targets
            + splat_targets,
)

font_res = custom_target('font_resources',
  input   : 'third_party/fonts/fonts.qrc',
  output  : 'qrc_fonts.cpp',
  depend_files : files('third_party/fonts/LiberationMono-Regular.ttf'),
  command : [rcc, '@INPUT@', '--name', 'fonts', '-o', '@OUTPUT@'],
)

# ── C++ sources ───────────────────────────────────────────────────────────────
reactor_cc = [
  'main.cc', 'app.cc', 'app_audio.cc', 'app_lut.cc', 'lut_match.cc', 'audio_bands.cc', 'audio_file.cc', 'audio_analyzer.cc', 'automation_lane.cc',
  'automation_lane_widget.cc', 'color_auto_lane_widget.cc', 'preview_widget.cc',
  'stained_glass.cc', 'camera_shake.cc', 'shake_track.cc', 'watercolor.cc', 'datamosh.cc',
  'layer_decoder.cc', 'pixel_sort.cc', 'slit_scan.cc', 'hud.cc', 'onnx_runtime.cc',
  'depth_model.cc', 'depth_pass.cc', 'app_depth.cc', 'branch_grower.cc',
  'reorderable_effect_list.cc', 'video_encoder.cc', 'waveform_widget.cc',
  'media_timeline_widget.cc', 'cinematic_target_widget.cc', 'image_offset_widget.cc',
  'camera_controller.cc', 'scene_3d.cc', 'scene_loader.cc', 'splat_cloud.cc',
  'gaussian_splats.cc', 'hud_text.cc', 'app_scene.cc',
]
reactor_h = [
  'app.h', 'audio_analysis.h', 'audio_analyzer.h', 'audio_bands.h', 'audio_pick.h', 'lut_match.h', 'audio_file.h', 'audio_frame_data.h',
  'automation_lane.h', 'automation_lane_widget.h', 'branch_grower.h',
  'camera_controller.h', 'camera_shake.h', 'cinematic_target_widget.h',
  'color_auto_lane_widget.h', 'datamosh.h', 'depth_model.h', 'depth_pass.h',
  'effect_3d_params.h', 'effect_params.h', 'environment_params.h', 'gaussian_splats.h',
  'hud.h', 'hud_text.h', 'image_offset_widget.h', 'layer_decoder.h',
  'media_timeline_widget.h', 'depth_input.h', 'onnx_runtime.h', 'particle_params.h', 'pixel_sort.h',
  'preview_widget.h', 'reorderable_effect_list.h', 'scene_3d.h', 'scene_loader.h',
  'shake_track.h', 'slit_scan.h', 'splat_cloud.h', 'splat_params.h', 'stained_glass.h',
  'stained_glass_params.h', 'video_encoder.h', 'watercolor.h', 'waveform_widget.h',
]
sources = []
foreach f : reactor_cc
  if f != 'main.cc'
    sources += files('kaos/reactor' / f)
  endif
endforeach

# The HUD's "C++ code" text types out these files: every source and header,
# embedded in the binary as :/kaos_sources/kaos/reactor/<file>.
_source_entries = []
_source_files   = []
foreach f : reactor_cc + reactor_h
  _source_entries += '        <file alias="kaos/reactor/@0@">@1@</file>'.format(
    f, meson.project_source_root() / 'kaos' / 'reactor' / f)
  _source_files += files('kaos/reactor' / f)
endforeach
_source_conf = configuration_data()
_source_conf.set('FILES', '\n'.join(_source_entries))
source_qrc = configure_file(
  input         : 'kaos/reactor/kaos_sources.qrc.in',
  output        : 'kaos_sources.qrc',
  configuration : _source_conf,
)
source_res = custom_target('source_resources',
  input        : source_qrc,
  output       : 'qrc_kaos_sources.cpp',
  depend_files : _source_files,
  command      : [rcc, '@INPUT@', '--name', 'kaos_sources', '-o', '@OUTPUT@'],
)


moc_files = qt6.preprocess(
  moc_headers     : ['kaos/reactor/app.h', 'kaos/reactor/preview_widget.h',
                     'kaos/reactor/reorderable_effect_list.h',
                     'kaos/reactor/waveform_widget.h',
                     'kaos/reactor/media_timeline_widget.h',
                     'kaos/reactor/cinematic_target_widget.h',
                     'kaos/reactor/image_offset_widget.h',
                     'kaos/reactor/automation_lane_widget.h',
                     'kaos/reactor/color_auto_lane_widget.h'],
  include_directories : inc,
  dependencies    : qt6_dep,
)

reactor_deps = [qt6_dep, sndfile_dep, fftw3f_dep, nlohmann_json_dep, zlib_dep, zstd_dep,
                avcodec_dep, avformat_dep, avutil_dep, swscale_dep, swresample_dep,
                ort_deps, dependency('dl', required : host_machine.system() != 'windows')]

# Everything but main(), shared by the program and the tests. Linked whole, so the
# Qt resources (shaders, font, sources) register themselves.
reactor_lib = static_library('kaos-reactor-core',
  sources,
  moc_files,
  shader_res,
  font_res,
  source_res,
  dependencies    : reactor_deps,
  cpp_args        : ort_args,
  include_directories : [inc, rhi_inc, third_party_inc],
)

executable('kaos-reactor',
  files('kaos/reactor/main.cc'),
  link_whole      : reactor_lib,
  dependencies    : reactor_deps,
  cpp_args        : ort_args,
  include_directories : [inc, rhi_inc, third_party_inc],
  install         : true,
)

# ── Tests (gtest, in test/) ───────────────────────────────────────────────────
gtest_dep = dependency('gtest', main : false, required : get_option('tests'))
if gtest_dep.found()
  subdir('test')
endif
