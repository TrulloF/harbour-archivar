Name:       harbour-archivar
Summary:    Archive manager with previews
Version:    0.4.0
Release:    1
Group:      Qt/Qt
License:    MIT
URL:        https://github.com/TrulloF/harbour-archivar

Requires:   sailfishsilica-qt5 >= 0.10.9
Requires:   libarchive
Requires:   qt5-qtsvg-plugin-imageformat-svg

BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  pkgconfig(Qt5Concurrent)
BuildRequires:  pkgconfig(libarchive)
BuildRequires:  desktop-file-utils

%description
Archivar shows, extracts, changes and creates archives (ZIP, 7z, tar.gz,
tar.xz, tar.bz2, tar.zst; RAR and ISO read only) and previews images
(including SVG and ICO) and text files inside them.

%define src_root %{_sourcedir}/..

%prep
# Nothing to unpack - we build directly from the source tree

%build
%qmake5 %{src_root}/harbour-archivar.pro
%make_build
lrelease %{src_root}/harbour-archivar.pro

%install
rm -rf %{buildroot}
mkdir -p %{buildroot}%{_bindir}
install -m 755 harbour-archivar %{buildroot}%{_bindir}/

mkdir -p %{buildroot}%{_datadir}/%{name}
cp -r %{src_root}/qml %{buildroot}%{_datadir}/%{name}/
mkdir -p %{buildroot}%{_datadir}/%{name}/translations
install -m 644 -p %{src_root}/translations/%{name}-*.qm %{buildroot}%{_datadir}/%{name}/translations/

mkdir -p %{buildroot}%{_datadir}/applications
install -m 644 -p %{src_root}/%{name}.desktop %{buildroot}%{_datadir}/applications/
desktop-file-install --delete-original       \
  --dir %{buildroot}%{_datadir}/applications  \
   %{buildroot}%{_datadir}/applications/*.desktop

for size in 86x86 108x108 128x128 172x172; do
    mkdir -p %{buildroot}%{_datadir}/icons/hicolor/${size}/apps
    install -m 644 -p %{src_root}/icons/${size}/%{name}.png \
        %{buildroot}%{_datadir}/icons/hicolor/${size}/apps/
done

%post
/usr/bin/update-desktop-database -q %{_datadir}/applications || :

%postun
/usr/bin/update-desktop-database -q %{_datadir}/applications || :

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
