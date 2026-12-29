# Project round trip: every control set, saved, loaded into a new window and
# compared, with the external files (song, pictures, LUT, 3D assets, HUD text).
project_roundtrip_test = executable('project-roundtrip-test',
  files('project_roundtrip_test.cc'),
  link_whole          : reactor_lib,
  dependencies        : [reactor_deps, gtest_dep],
  include_directories : [inc, rhi_inc, third_party_inc],
)
test('project round trip', project_roundtrip_test,
     env     : {'QT_QPA_PLATFORM' : 'offscreen', 'TMPDIR' : meson.current_build_dir()},
     timeout : 900)
