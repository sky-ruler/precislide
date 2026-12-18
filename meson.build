project('precislide', 'c',
  version: '0.9.0',
  license: 'MIT',
  default_options: [
    'c_std=c11',
    'warning_level=3',
    'optimization=2'
  ]
)

add_project_arguments('-D_POSIX_C_SOURCE=200809L', language: 'c')

cc = meson.get_compiler('c')
m_dep = cc.find_library('m', required: true)
threads_dep = dependency('threads', required: true)

dbus_dep = dependency('dbus-1', required: get_option('dbus'))
pw_dep = dependency('libpipewire-0.3', required: get_option('pipewire'))
pulse_dep = dependency('libpulse', required: get_option('pulse'))
alsa_dep = dependency('alsa', required: get_option('alsa'))
udev_dep = dependency('libudev', required: get_option('udev'))
evdev_dep = dependency('libevdev', required: get_option('evdev'))
ddc_opt = get_option('ddcutil')

deps = [m_dep, threads_dep]
backend_c_args = []
if dbus_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_DBUS=1'
  deps += dbus_dep
endif
if pw_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_PIPEWIRE=1'
  deps += pw_dep
endif
if pulse_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_PULSE=1'
  deps += pulse_dep
endif
if alsa_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_ALSA=1'
  deps += alsa_dep
endif
if udev_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_UDEV=1'
  deps += udev_dep
endif
if evdev_dep.found()
  backend_c_args += '-DPRECISLIDE_HAVE_EVDEV=1'
  deps += evdev_dep
endif
if not ddc_opt.disabled()
  backend_c_args += '-DPRECISLIDE_HAVE_DDCUTIL=1'
endif

inc = include_directories('include')

core_srcs = files(
  'src/core/log.c',
  'src/core/curve.c',
  'src/core/filter.c',
  'src/core/worker.c',
  'src/config/config.c',
  'src/input/evdev_input.c',
  'src/gesture/matcher.c',
  'src/gesture/classifier.c',
  'src/actions/uinput_device.c',
  'src/actions/mpris.c',
  'src/actions/exec_custom.c',
  'src/ipc/ipc.c',
  'src/backends/dbus_common.c',
  'src/backends/ctx/ctx.c',
  'src/backends/audio/audio_pipewire.c',
  'src/backends/audio/audio_pulse.c',
  'src/backends/audio/audio_alsa.c',
  'src/backends/audio/audio_registry.c',
  'src/backends/bright/bright_sysfs_common.c',
  'src/backends/bright/bright_kde.c',
  'src/backends/bright/bright_gnome.c',
  'src/backends/bright/bright_logind.c',
  'src/backends/bright/bright_ddc.c',
  'src/backends/bright/bright_kbd.c',
  'src/backends/bright/bright_sysfs.c',
  'src/backends/bright/bright_registry.c',
  'src/backends/osd/osd_kde.c',
  'src/backends/osd/osd_gnome.c',
  'src/backends/osd/osd_swayosd.c',
  'src/backends/osd/osd_wob.c',
  'src/backends/osd/osd_notify.c',
  'src/backends/osd/osd_registry.c'
)

executable('precislided',
  core_srcs + files('src/daemon/main.c'),
  include_directories: inc,
  c_args: backend_c_args,
  dependencies: deps,
  install: true
)

executable('precislide-ctl',
  files('src/ctl/precislide_ctl.c'),
  include_directories: inc,
  install: true
)

install_data('scripts/precislide-setup.sh',
  rename: 'precislide-setup',
  install_dir: get_option('bindir'),
  install_mode: 'rwxr-xr-x'
)

install_data('scripts/precislide-cli.sh',
  rename: 'precislide',
  install_dir: get_option('bindir'),
  install_mode: 'rwxr-xr-x'
)

datadir = get_option('datadir')

install_data('presets/config.toml.example',
  install_dir: join_paths(datadir, 'precislide')
)

install_data('packaging/xdg/precislide-studio.desktop',
  install_dir: join_paths(datadir, 'applications')
)

install_data('packaging/xdg/io.github.sky_ruler.precislide.svg',
  install_dir: join_paths(datadir, 'icons/hicolor/scalable/apps')
)

install_data('packaging/xdg/io.github.sky_ruler.precislide.metainfo.xml',
  install_dir: join_paths(datadir, 'metainfo')
)

install_man(
  'packaging/man/precislide.1',
  'packaging/man/precislided.8',
  'packaging/man/precislide.toml.5'
)

install_data('packaging/completions/precislide.bash',
  rename: 'precislide',
  install_dir: join_paths(datadir, 'bash-completion/completions')
)

install_data('packaging/completions/_precislide',
  install_dir: join_paths(datadir, 'zsh/site-functions')
)

install_data('packaging/completions/precislide.fish',
  install_dir: join_paths(datadir, 'fish/vendor_completions.d')
)

svc_conf = configuration_data()
svc_conf.set('BINDIR', join_paths(get_option('prefix'), get_option('bindir')))
configure_file(
  input: 'packaging/systemd/precislided.service',
  output: 'precislided.service',
  configuration: svc_conf,
  install: true,
  install_dir: join_paths(get_option('prefix'), 'lib/systemd/user')
)

configure_file(
  input: 'packaging/xdg/precislide-daemon.desktop',
  output: 'precislide-daemon.desktop',
  configuration: svc_conf,
  install: true,
  install_dir: join_paths(get_option('sysconfdir'), 'xdg/autostart')
)

if get_option('udev_rules')
  install_data('packaging/udev/60-precislide.rules',
    install_dir: join_paths(get_option('prefix'), 'lib/udev/rules.d')
  )
endif

if get_option('tests')
  test_curve = executable('test_curve', files('tests/test_curve.c', 'src/core/curve.c', 'src/core/filter.c', 'src/core/log.c'), include_directories: inc, dependencies: [m_dep])
  test_config = executable('test_config', files('tests/test_config.c', 'src/config/config.c', 'src/core/curve.c', 'src/core/log.c', 'src/actions/uinput_device.c'), include_directories: inc, dependencies: [m_dep])
  test_input = executable('test_input', files('tests/test_input.c', 'src/input/evdev_input.c', 'src/gesture/matcher.c', 'src/gesture/classifier.c', 'src/config/config.c', 'src/core/curve.c', 'src/core/filter.c', 'src/core/log.c', 'src/actions/uinput_device.c', 'src/ipc/ipc.c'), include_directories: inc, dependencies: [m_dep])
  test_ipc_v2 = executable('test_ipc_v2', files('tests/test_ipc_v2.c', 'src/ipc/ipc.c', 'src/backends/audio/audio_registry.c', 'src/core/log.c'), include_directories: inc, dependencies: [m_dep])
  test_replay = executable('test_replay', files('tests/test_replay.c', 'src/input/evdev_input.c', 'src/gesture/matcher.c', 'src/gesture/classifier.c', 'src/config/config.c', 'src/core/curve.c', 'src/core/filter.c', 'src/core/log.c', 'src/actions/uinput_device.c', 'src/ipc/ipc.c', 'src/backends/osd/osd_wob.c'), include_directories: inc, dependencies: [m_dep])
  osd_dbus_c_args = dbus_dep.found() ? ['-DPRECISLIDE_HAVE_DBUS=1'] : []
  osd_dbus_deps = dbus_dep.found() ? [m_dep, dbus_dep] : [m_dep]
  test_osd_dbus = executable('test_osd_dbus', files('tests/test_osd_dbus.c', 'src/backends/osd/osd_swayosd.c', 'src/backends/bright/bright_gnome.c', 'src/backends/dbus_common.c', 'src/core/log.c'), include_directories: inc, c_args: osd_dbus_c_args, dependencies: osd_dbus_deps)
  fuzz_config_test = executable('fuzz_config_test', files('tests/fuzz/fuzz_driver.c', 'tests/fuzz/fuzz_config.c', 'src/config/config.c', 'src/core/curve.c', 'src/core/log.c', 'src/actions/uinput_device.c'), include_directories: inc, dependencies: [m_dep])
  fuzz_evdev_test = executable('fuzz_evdev_test', files('tests/fuzz/fuzz_driver.c', 'tests/fuzz/fuzz_evdev.c', 'src/input/evdev_input.c', 'src/gesture/matcher.c', 'src/gesture/classifier.c', 'src/config/config.c', 'src/core/curve.c', 'src/core/filter.c', 'src/core/log.c', 'src/actions/uinput_device.c', 'src/ipc/ipc.c'), include_directories: inc, dependencies: [m_dep])
  fuzz_ipc_test = executable('fuzz_ipc_test', files('tests/fuzz/fuzz_driver.c', 'tests/fuzz/fuzz_ipc.c', 'src/ipc/ipc.c', 'src/core/log.c'), include_directories: inc, dependencies: [m_dep])
  test('curve_and_filter', test_curve)
  test('config_and_validator', test_config)
  test('input_and_gesture_replay', test_input)
  test('ipc_v2_and_stream_matching', test_ipc_v2)
  test('hardware_evdev_trace_replay', test_replay)
  test('osd_swayosd_dbus_wire', test_osd_dbus)
  test('fuzz_config_regression', fuzz_config_test, args: files('tests/fuzz/corpus/config/valid_rich.toml', 'tests/fuzz/corpus/config/edge_overflow.toml'))
  test('fuzz_evdev_regression', fuzz_evdev_test, args: files('tests/fuzz/corpus/evdev/seed_4f.bin', 'tests/fuzz/corpus/evdev/seed_semimt.bin'))
  test('fuzz_ipc_regression', fuzz_ipc_test, args: files('tests/fuzz/corpus/ipc/subscribe_dry.json', 'tests/fuzz/corpus/ipc/dgram_app_vol.txt'))
endif
