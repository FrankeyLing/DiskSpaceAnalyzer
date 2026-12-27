#!/usr/bin/env bash
# Resolve binary dependencies using the libraries on the build host.
set -euo pipefail
umask 022

name=disk-space-analyzer
version=1.3.0
arch=$(dpkg --print-architecture)
package="${name}_${version}_${arch}.deb"
work=${1:?Run make deb to stage the package}
install -Dm644 LICENSE "$work/root/usr/share/doc/$name/copyright"

(
    cd "$work"
    # dpkg-shlibdeps reads source metadata relative to its working directory.
    mkdir debian root/DEBIAN
    printf 'Source: %s\n' "$name" > debian/control
    deps=$(dpkg-shlibdeps -O "root/usr/bin/$name" | sed -n 's/^shlibs:Depends=//p')
    test -n "$deps"
    cat > root/DEBIAN/control <<EOF
Package: $name
Version: $version
Architecture: $arch
Maintainer: FrankeyLing <49284079+FrankeyLing@users.noreply.github.com>
Section: utils
Priority: optional
Depends: $deps
Homepage: https://github.com/FrankeyLing/DiskSpaceAnalyzer
Description: Native disk usage viewer for Linux
 Browse folders by allocated space and apparent size in a tabbed window
 or report byte counts from the command line.
EOF
    dpkg-deb --root-owner-group --build root "$package"
)
mv -f -- "$work/$package" "build/$package"
printf 'Created build/%s\n' "$package"
