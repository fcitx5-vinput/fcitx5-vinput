%global debug_package %{nil}

Name:           vinput-lite
Version:        @VINPUT_VERSION@
Release:        1%{?dist}
Summary:        Voice input daemon, CLI, and GUI for Linux desktops (Lite build)
License:        GPL-3.0-only
URL:            https://github.com/vinput-universe/vinput
Source0:        %{url}/archive/v%{version}/vinput-%{version}.tar.gz

Provides:       vinput = %{version}-%{release}
Conflicts:      vinput

BuildRequires:  cmake >= 3.16
BuildRequires:  ninja-build
BuildRequires:  clang
BuildRequires:  mold
BuildRequires:  pkgconfig
BuildRequires:  gettext
BuildRequires:  systemd-rpm-macros
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6LinguistTools)
BuildRequires:  pkgconfig(libcurl)
BuildRequires:  pkgconfig(libarchive)
BuildRequires:  pkgconfig(libpulse)
BuildRequires:  pkgconfig(libsystemd)

Requires:       systemd
Requires:       qt6-qtbase
Recommends:     pulseaudio-daemon
Recommends:     opus

%description
Core voice input daemon, CLI, and Qt configuration GUI with cloud ASR and LLM
post-processing (Lite build, without local ASR). Pair with fcitx5-vinput,
fcitx4-vinput, or ibus-vinput.

%prep
%autosetup -n vinput-%{version}

%build
export CC=clang
export CXX=clang++
%cmake -G Ninja \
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
%cmake_build

%install
%cmake_install

%post
%systemd_user_post vinput-daemon.service

%preun
%systemd_user_preun vinput-daemon.service

%files
%license LICENSE
%{_bindir}/vinput
%{_bindir}/vinput-daemon
%{_bindir}/vinput-gui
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

%changelog
* Sun Dec 13 2026 xifan2333 <noreply@github.com> - 3.0.0-1
- Rename to vinput-lite core package for 3.0 multi-frontend split
