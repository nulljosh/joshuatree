#!/bin/sh
# Signs a Pi kernel with CI's release key (13.27.6): release.yml runs it on each release's kernel8.img, so a Pi's `update`
# installs it with no step on Joshua's Mac. It signs SHA-256 of "JTAPP1\0os.image\0" IMAGE, as tools/update-sign.sh does with
# the app key, but first refuses unless KEY's public half is the one HEADER holds (arch/arm64/release_key.h): a signature by
# any other key is one every Pi would refuse. tools/checks/arm64-update-check.py stages an update signed by this script.
#   tools/release-sign.sh IMAGE KEY.pem HEADER.h OUT.sig
set -e
[ $# = 4 ] || { echo "usage: tools/release-sign.sh IMAGE KEY.pem HEADER.h OUT.sig"; exit 2; }
img=$1; key=$2; hdr=$3; out=$4
[ -f "$img" ] && [ -f "$key" ] && [ -f "$hdr" ] || { echo "release-sign: $img, $key or $hdr is missing"; exit 1; }
want=$(python3 -c "import re,sys;print(''.join(re.findall(r'0x([0-9a-fA-F]{2})',open(sys.argv[1]).read())).lower())" "$hdr")
have=$(openssl ec -in "$key" -pubout -outform DER 2>/dev/null | tail -c 65 | od -An -v -tx1 | tr -d ' \n')
[ "${#have}" = 130 ] || { echo "release-sign: $key is not a P-256 key"; exit 1; }
[ "$want" = "$have" ] || { echo "release-sign: $key is not the key $hdr trusts, so a Pi would refuse its signature; nothing signed"; exit 1; }
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
{ printf 'JTAPP1\000os.image\000'; cat "$img"; } > "$dir/msg"
openssl dgst -sha256 -sign "$key" -out "$out" "$dir/msg"
echo "release-sign: $img signed with the key $hdr trusts: $out"
