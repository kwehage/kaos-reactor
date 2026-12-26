# Overlay for Microsoft's prebuilt ONNX Runtime packages: exports the headers,
# and the directory and file name of the shared library, which kaos-reactor
# loads at run time (it is never linked).
project('onnxruntime', 'c', version : '1.32.0', license : 'MIT')

onnxruntime_dep = declare_dependency(include_directories : include_directories('include'))
lib_dir = meson.current_source_dir() / 'lib'
if host_machine.system() == 'windows'
  lib_file = 'onnxruntime.dll'
else
  lib_file = 'libonnxruntime.so.' + meson.project_version()
endif

if get_option('install_lib')
  if host_machine.system() == 'windows'
    install_data('lib' / lib_file, install_dir : get_option('bindir'))
  else
    install_data('lib' / lib_file, install_dir : get_option('prefix') / 'lib' / 'kaos-reactor',
                 rename : 'libonnxruntime.so.1')
  endif
endif
