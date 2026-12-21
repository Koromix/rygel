#!/bin/sh

set -e
cd "$(dirname $0)/../../../.."

if [ -z "$NOTARY_PROFILE" ]; then
    echo "Missing NOTARY_PROFILE value" >&2
    exit 1
fi
if [ -z "$CODESIGN_IDENTITY" ]; then
    echo "Missing CODESIGN_IDENTITY (Developer ID Application) value" >&2
    exit 1
fi
if [ -z "$PRODUCTSIGN_IDENTITY" ]; then
    echo "Missing PRODUCTSIGN_IDENTITY (Developer ID Installer) value" >&2
    exit 1
fi

if ! xcrun notarytool history --keychain-profile "$NOTARY_PROFILE" > /dev/null 2>&1; then
    echo "Error: notarytool keychain profile '$NOTARY_PROFILE' is missing or invalid" >&2
    echo "Store your App Store Connect API key with:" >&2
    echo "  xcrun notarytool store-credentials \"$NOTARY_PROFILE\" --key <AuthKey.p8> --key-id <id> --issuer <id>" >&2
    exit 1
fi

echo "signing identity (application): $CODESIGN_IDENTITY"
echo "signing identity (installer):   $PRODUCTSIGN_IDENTITY"
echo "notarytool profile:             $NOTARY_PROFILE"

./bootstrap.sh
./felix -pDebug rekkord

VERSION=$(bin/Debug/rekkord --version | awk -F'[ _]' '/^rekkord/ {print $2}')
PACKAGE_DIR=bin/Packages/rekkord/macos/rekkord_${VERSION}/pkg
ROOT_DIR=bin/Packages/rekkord/macos/rekkord_${VERSION}/root
PKG_FILENAME=bin/Packages/rekkord_${VERSION}_macos.pkg
TAR_FILENAME=bin/Packages/rekkord_${VERSION}_macos.tar

rm -rf "$PACKAGE_DIR" "$ROOT_DIR"
mkdir -p "$PACKAGE_DIR" "$ROOT_DIR"

install -m0644 src/rekkord/README.md "$PACKAGE_DIR/README.md"
install -m0644 LICENSE.txt "$PACKAGE_DIR/LICENSE.txt"

./felix -pFast --host=x86_64 -O bin/x86_64 rekkord
./felix -pFast --host=ARM64 -O bin/ARM64 rekkord
lipo -create -output "$PACKAGE_DIR/rekkord" bin/x86_64/rekkord bin/ARM64/rekkord

# Hardened runtime and a secure timestamp are required for notarization
codesign --force --options runtime --timestamp --sign "$CODESIGN_IDENTITY" "$PACKAGE_DIR/rekkord"
codesign --verify --strict --verbose=2 "$PACKAGE_DIR/rekkord"

mkdir -p "$ROOT_DIR/usr/local/bin" "$ROOT_DIR/usr/local/share/doc/rekkord"
install -m0755 "$PACKAGE_DIR/rekkord" "$ROOT_DIR/usr/local/bin/rekkord"
install -m0644 src/rekkord/README.md "$ROOT_DIR/usr/local/share/doc/rekkord/README.md"
install -m0644 LICENSE.txt "$ROOT_DIR/usr/local/share/doc/rekkord/LICENSE.txt"

rm -f "$PKG_FILENAME" "$PKG_FILENAME.signed"
pkgbuild --root "$ROOT_DIR" --identifier org.rekkord --version $VERSION --install-location / "$PKG_FILENAME"

productsign --sign "$PRODUCTSIGN_IDENTITY" "$PKG_FILENAME" "$PKG_FILENAME.signed"
mv "$PKG_FILENAME.signed" "$PKG_FILENAME"

xcrun notarytool submit "$PKG_FILENAME" --keychain-profile "$NOTARY_PROFILE" --wait
xcrun stapler staple "$PKG_FILENAME"
xcrun stapler validate "$PKG_FILENAME"
spctl -a -vv -t install "$PKG_FILENAME"

tar -C "$(dirname $PACKAGE_DIR)" -c "$(basename $PACKAGE_DIR)" | gzip > "$TAR_FILENAME.gz"
tar -C "$(dirname $PACKAGE_DIR)" -c "$(basename $PACKAGE_DIR)" | xz > "$TAR_FILENAME.xz"
