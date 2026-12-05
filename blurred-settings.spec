Name:           blurred-settings
Version:        0.1.0
Release:        1%{?dist}
Summary:        Live appearance, superellipse, and Wayfire settings for the Blurred suite
License:        GPL-3.0-or-later
URL:            https://github.com/volo/blurred-settings
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  pkgconfig
BuildRequires:  pkgconfig(gtk4)
BuildRequires:  pkgconfig(gio-2.0)

%description
Control center for the Blurred Wayland desktop suite, providing live dark/light
mode switching, dynamic accent gradients, superellipse curve tuning, GTK3/4 & Qt
palette sync, and Wayfire Kawase blur configuration.

%prep
%setup -q

%build
%make_build PREFIX=%{_prefix}

%install
%make_install PREFIX=%{_prefix}

%files
%{_datadir}/icons/hicolor/scalable/apps/blurred_settings.svg
%{_bindir}/blurred_settings
%{_datadir}/blurred_settings/
%{_datadir}/applications/blurred_settings.desktop

%changelog
* Tue Nov 24 2026 Blurred Desktop Suite <dev@blurred-desktop> - 0.1.0-1
- Initial RPM release for openSUSE Tumbleweed
