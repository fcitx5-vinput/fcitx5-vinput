%global debug_package %{nil}
%bcond_without local_asr

%if %{with local_asr}
%global sherpa_onnx_ver @SHERPA_ONNX_VERSION@
%global __provides_exclude_from ^%{_libdir}/vinput/.*$
%global __requires_exclude_from ^%{_libdir}/vinput/.*$
%global __requires_exclude ^lib(onnxruntime|sherpa-onnx-c-api|sherpa-onnx-cxx-api)\.so(\(.*\))?$

Name:           vinput
Source1:        sherpa-onnx-v%{sherpa_onnx_ver}-linux-x64-shared-no-tts.tar.bz2
%else
Name:           vinput-lite
%endif

Version:        @VINPUT_VERSION@
Release:        1
Summary:        Offline and cloud voice input daemon, CLI, and GUI for Linux desktops
License:        GPL-3.0-only
URL:            https://github.com/vinput-universe/vinput
Source0:        %{url}/archive/v%{version}/vinput-%{version}.tar.gz

%if ! %{with local_asr}
Provides:       vinput = %{version}-%{release}
Conflicts:      vinput
%else
Conflicts:      vinput-lite
%endif

BuildRequires:  cmake >= 3.23
BuildRequires:  ninja
BuildRequires:  clang17
BuildRequires:  mold
BuildRequires:  gettext-tools
BuildRequires:  pkg-config
BuildRequires:  systemd-rpm-macros
BuildRequires:  qt6-base-devel
BuildRequires:  qt6-tools-devel
BuildRequires:  libcurl-devel
BuildRequires:  libarchive-devel
BuildRequires:  libopenblas_pthreads-devel
BuildRequires:  libpulse-devel
BuildRequires:  systemd-devel
BuildRequires:  lapack-devel
BuildRequires:  openblas-common-devel
%if %{with local_asr}
BuildRequires:  fcitx5-devel
BuildRequires:  fcitx-devel
BuildRequires:  ibus-devel
%endif

Requires:       systemd
Recommends:     (pipewire-pulseaudio or pulseaudio)
Recommends:     libopus0

%description
Core voice input daemon, CLI, and Qt configuration GUI for Linux desktops with
local and cloud ASR, and LLM post-processing via OpenAI-compatible APIs.
Install a frontend subpackage (fcitx5-vinput, fcitx4-vinput, or ibus-vinput)
for desktop input method integration.

%if %{with local_asr}
%package -n fcitx5-vinput
Summary:        Fcitx5 input method frontend for Vinput
Requires:       vinput = %{version}-%{release}
Requires:       fcitx5 >= 5.0.5

%description -n fcitx5-vinput
Fcitx5 addon that connects to vinput-daemon over D-Bus for push-to-talk
voice dictation, voice commands, and scene selection.

%package -n fcitx4-vinput
Summary:        Fcitx4 input method frontend for Vinput
Requires:       vinput = %{version}-%{release}
Requires:       fcitx

%description -n fcitx4-vinput
Fcitx4 global module addon that connects to vinput-daemon over D-Bus
for push-to-talk voice dictation and scene selection.

%package -n ibus-vinput
Summary:        IBus input method frontend for Vinput
Requires:       vinput = %{version}-%{release}
Requires:       ibus

%description -n ibus-vinput
Lightweight IBus engine that connects to vinput-daemon over D-Bus for
push-to-talk voice dictation and scene selection.
%endif

%prep
%autosetup -n vinput-%{version}

%build
export CC=clang-17
export CXX=clang++-17
%if %{with local_asr}
bash scripts/build-sherpa-onnx.sh %{sherpa_onnx_ver} %{_builddir}/sherpa-onnx-install %{SOURCE1}
cmake -S . -B build -G Ninja \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
    -DCMAKE_INSTALL_LIBEXECDIR=%{_libexecdir} \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH=%{_builddir}/sherpa-onnx-install \
    -DVINPUT_BUILD_CORE=ON \
    -DVINPUT_ENABLE_LOCAL_ASR=ON \
    -DVINPUT_BUILD_FCITX5_ADDON=ON \
    -DVINPUT_BUILD_FCITX4_ADDON=ON \
    -DVINPUT_BUILD_IBUS_FRONTEND=ON \
    -DBUILD_TESTING=OFF \
    -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=mold \
    -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=mold \
    -DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=mold \
    -DVINPUT_PROJECT_VERSION=%{version} \
    -DVINPUT_PACKAGE_RELEASE=%{release} \
    -DVINPUT_PACKAGE_HOMEPAGE_URL=%{url}
%else
cmake -S . -B build -G Ninja \
    -DCMAKE_INSTALL_PREFIX=%{_prefix} \
    -DCMAKE_INSTALL_LIBDIR=%{_libdir} \
    -DCMAKE_INSTALL_LIBEXECDIR=%{_libexecdir} \
    -DCMAKE_BUILD_TYPE=Release \
    -DVINPUT_BUILD_CORE=ON \
    -DVINPUT_ENABLE_LOCAL_ASR=OFF \
    -DVINPUT_BUILD_FCITX5_ADDON=OFF \
    -DVINPUT_BUILD_FCITX4_ADDON=OFF \
    -DVINPUT_BUILD_IBUS_FRONTEND=OFF \
    -DBUILD_TESTING=OFF \
    -DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=mold \
    -DCMAKE_SHARED_LINKER_FLAGS=-fuse-ld=mold \
    -DCMAKE_MODULE_LINKER_FLAGS=-fuse-ld=mold \
    -DVINPUT_PROJECT_VERSION=%{version} \
    -DVINPUT_PACKAGE_RELEASE=%{release} \
    -DVINPUT_PACKAGE_HOMEPAGE_URL=%{url}
%endif
cmake --build build

%install
DESTDIR=%{buildroot} cmake --install build --prefix %{_prefix} --verbose

%post
%systemd_user_post vinput-daemon.service

%preun
%systemd_user_preun vinput-daemon.service

%files
%license LICENSE
%{_bindir}/vinput
%{_bindir}/vinput-daemon
%{_bindir}/vinput-gui
%if %{with local_asr}
%{_libdir}/vinput/
%endif
%{_datadir}/dbus-1/services/org.vinput.Daemon.service
%{_datadir}/systemd/user/vinput-daemon.service
%{_datadir}/locale/*/LC_MESSAGES/vinput.mo
%{_datadir}/vinput/
%{_datadir}/applications/vinput-gui.desktop
%{_datadir}/icons/hicolor/
%{_mandir}/man*/*
%{_mandir}/*/man*/*
%{_datadir}/bash-completion/completions/vinput
%{_datadir}/zsh/site-functions/_vinput
%{_datadir}/fish/vendor_completions.d/vinput.fish
%{_prefix}/lib/udev/rules.d/70-vinput.rules

%if %{with local_asr}
%files -n fcitx5-vinput
%license LICENSE
%{_libdir}/fcitx5/fcitx5-vinput.so
%{_datadir}/fcitx5/addon/vinput.conf

%files -n fcitx4-vinput
%license LICENSE
%{_libdir}/fcitx/fcitx-vinput.so
%{_datadir}/fcitx/addon/fcitx-vinput.conf

%files -n ibus-vinput
%license LICENSE
%{_libexecdir}/ibus-engine-vinput
%{_datadir}/ibus/component/vinput.xml
%endif

%changelog
* Sun Dec 13 2026 xifan2333 <noreply@github.com> - @VINPUT_VERSION@-1
- Split vinput core and Fcitx5/Fcitx4/IBus frontend subpackages for 3.0
