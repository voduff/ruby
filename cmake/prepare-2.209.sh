#!/usr/bin/env bash
# Geode 5 runs in 2.209, but its SDK has the headers of 2.2081, and the published bindings of 2.209 don't compile. This
# makes copies of both and repairs them.   prepare-2.209.sh <Geode SDK 5.11> <bindings> <folder for the copies>
set -euo pipefail
here="$(dirname "$(readlink -f "$0")")" sdk="$1" bindings="$2" to="$3"
[ -f "$to/done" ] && exit 0
mkdir -p "$to/sdk" "$to/bindings"
cp -r "$sdk/." "$to/sdk/"
patch -d "$to/sdk" -p1 < "$here/geode-5.11-for-2.209.patch"
sed -i 's/void scrollWheel(float y/bool scrollWheel(float y/' "$to"/sdk/loader/include/Geode/ui/Scroll{bar,Layer}.hpp
# The engine's import library needs the new functions, too.
engine="$to/sdk/loader/include/link/win64/libcocos2d.lib"
printf '%s\n' 'LIBRARY libcocos2d.dll' EXPORTS '?offsetPosition@CCNode@cocos2d@@UEAAXMM@Z' '?applyScale@CCNode@cocos2d@@UEAAXM@Z' '?handleGlobalAction@CCKeyboardActionManager@cocos2d@@UEAA_NH_N@Z' > "$to/new.def"
llvm-lib /nologo /machine:x64 "/def:$to/new.def" "/out:$to/new.lib"
llvm-lib /nologo "/out:$to/both.lib" "$engine" "$to/new.lib"
mv "$to/both.lib" "$engine"

cp -r "$bindings"/{CMakeLists.txt,cmake,codegen} "$to/bindings/"
mkdir "$to/bindings/bindings"
cp -r "$bindings"/bindings/{2.209,include} "$to/bindings/bindings/"
classes="$to/bindings/bindings/2.209/GeometryDash.bro"
sed -i -E 's/virtual TodoReturn ownsTouchPrio\(/virtual bool ownsTouchPrio(/; s/virtual TodoReturn actionsForKey\(/virtual std::vector<int> actionsForKey(/' "$classes"
needs() {  # <class> <the one that it contains>
  perl -0pi -e "s/(\[\[link\(android\))(?:, depends\((.*?)\))?\]\]\n(?=class $1 )/\$1 . ', depends(' . (\$2 ? \"\$2, \" : '') . '$2)]]' . \"\\n\"/e or die '$1 is not where it was in the bindings'" "$classes"
}
needs MusicArtistObject GJLinkObject
needs MusicDownloadManager GJLinkObject
needs SongInfoLayer GJLinkObject
needs SongInfoObject GJLinkObject
needs CCTextInputNode EmoteToken
needs SequenceTriggerGameObject SequenceTriggerState
needs GJEffectManager EffectManagerState
# These two have the fields of 2.2081, but in 2.209 there are new ones in between. This puts all that Ruby uses in its place,
# as read from the machine code. ObjectPainter.hpp checks it. Don't trust the fields that nobody has looked up.
new_fields() {  # <class> <the field after them> <bytes>
  perl -0pi -e "s/(\nclass $1 .*?)(\n    [^\n;]*\b$2;)/\$1\n    PAD = win $3;\$2/s or die '$1 has no $2'" "$classes"
}
new_fields GJBaseGameLayer m_effectManager 0x58
new_fields GJBaseGameLayer m_visibilityGroups 0x8
new_fields GJBaseGameLayer m_objectLayer 0xc0
new_fields GJBaseGameLayer m_loadingProgress 0x10
new_fields GJBaseGameLayer m_resetActiveObjects 0x8
new_fields GJBaseGameLayer m_cameraWidth 0x8
new_fields GJBaseGameLayer m_anticheatSpike 0x58
new_fields PlayLayer m_blendingColors 0x100
# The game's inline functions, written again by the authors of the bindings. Two files use fields that don't exist, and two
# call functions with an argument too many. Ruby calls none of them.
inline="$to/bindings/bindings/2.209/inline"
truncate -s 0 "$inline/GJPFollowCommandLayer.cpp"
sed -i -E '/m_youtube|m_extraArtists\b/d' "$inline/SongInfoObject.cpp"
sed -i 's/registerForcePrio(this, 2, 0)/registerForcePrio(this, 2)/' "$inline/CCBlockLayer.cpp"
sed -i 's/CompressedFile(filename.c_str(), true)/CompressedFile(filename.c_str())/' "$inline/GManager.cpp"
touch "$to/done"
