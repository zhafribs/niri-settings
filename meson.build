project(
  'niri-settings',
  ['c', 'cpp'],
  version: files('VERSION'),
  meson_version: '>=1.1',
  default_options: [
    'cpp_std=c++23',
    'cpp_extensions=false',
    'warning_level=2',
    'b_ndebug=if-release',
  ],
)

cc = meson.get_compiler('c')
cpp = meson.get_compiler('cpp')

noctalia_ui_build_codecs = true
noctalia_ui_system_wuffs = false
subdir('vendor/noctalia-ui')

nlohmann_dep = dependency('nlohmann_json')
glib_dep = dependency('glib-2.0')
gio_dep = dependency('gio-2.0')
xkbcommon_dep = dependency('xkbcommon')

app_cpp_args = [
  '-Wno-missing-field-initializers',
  '-DNIRI_SETTINGS_VERSION="' + meson.project_version() + '"',
  '-DNIRI_SETTINGS_INSTALL_PREFIX="' + get_option('prefix') + '"',
  '-DNIRI_SETTINGS_INSTALL_DATADIR="' + get_option('datadir') + '"',
  '-DNIRI_SETTINGS_SOURCE_ASSETS="' + meson.current_source_dir() / 'assets' + '"',
  '-DNIRI_SETTINGS_SOURCE_LIBRARY_ASSETS="' + meson.current_source_dir() / 'vendor/noctalia-ui/assets' + '"',
]

app_sources = files(
  'src/main.cpp',
  'src/app/application.cpp',
  'src/app/assets.cpp',
  'src/app/palette.cpp',
  'src/app/schema_form.cpp',
  'src/app/window.cpp',
  'src/app/pages/overview.cpp',
  'src/app/pages/displays.cpp',
  'src/app/pages/keybinds.cpp',
  'src/app/pages/autostart.cpp',
  'src/app/pages/rules.cpp',
  'src/app/pages/gestures.cpp',
  'src/app/pages/animations.cpp',
  'src/app/pages/check.cpp',
  'src/app/pages/files.cpp',
  'src/app/pages/transfer.cpp',
  'src/app/pages/welcome.cpp',
  'src/core/backend.cpp',
  'src/core/command.cpp',
  'src/core/file_io.cpp',
  'src/core/schema.cpp',
)

app_deps = [
  noctalia_ui_dep,
  noctalia_ui_codecs_dep,
  nlohmann_dep,
  glib_dep,
  gio_dep,
  xkbcommon_dep,
]

executable(
  'niri-settings',
  app_sources,
  dependencies: app_deps,
  include_directories: [include_directories('src'), include_directories('.')],
  cpp_args: app_cpp_args,
  install: true,
)

install_data(
  'assets/niri-settings.png',
  install_dir: get_option('datadir') / 'niri-settings' / 'assets',
)

install_subdir(
  'vendor/noctalia-ui/assets',
  install_dir: get_option('datadir') / 'niri-settings' / 'assets',
  strip_directory: true,
)

install_data(
  'assets/dev.noctalia.NiriSettings.desktop',
  install_dir: get_option('datadir') / 'applications',
)

install_data(
  'assets/niri-settings.png',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / '512x512' / 'apps',
)

install_data(
  'assets/niri-settings.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps',
)
