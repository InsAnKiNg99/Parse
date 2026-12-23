#!/usr/bin/env bash
# Collect attribution for the precise set of DLLs copied by portable_windows.py.
set -euo pipefail
bundle="$1"
sources="$2"
notices="$bundle/share/parse/runtime"
mkdir -p "$sources" "$notices"
cp build/package-runtime/{curl,libarchive}.tar.gz tools/windows_runtime.sh "$sources/"
index="$(mktemp)"
trap 'rm -f "$index"' EXIT
pacman -Ql | tr -d '\r' > "$index"
declare -A seen
for file in "$bundle"/bin/*.dll; do
  dll="$(basename "$file")"
  if [[ -f "stage/bin/$dll" ]]; then
    cmp "$file" "stage/bin/$dll"
    echo "$dll private build (tools/windows_runtime.sh)" >> "$notices/providers.txt"
    continue
  fi
  cmp "$file" "/ucrt64/bin/$dll"
  owner="$(awk -v path="/ucrt64/bin/$dll" 'tolower($2)==tolower(path) {print $1; exit}' "$index")"
  test -n "$owner" || { echo "Unknown DLL owner: $dll" >&2; exit 1; }
  echo "$dll $(pacman -Q "$owner")" | tee -a "$notices/providers.txt"
  if [[ -n "${seen[$owner]:-}" ]]; then continue; fi
  seen[$owner]=1
  target="$notices/$owner"
  mkdir -p "$target"
  pacman -Qi "$owner" > "$target/package.txt"
  while IFS= read -r item; do
    if [[ -f "$item" ]]; then
      dst="$target/${item#/ucrt64/share/licenses/}"
      mkdir -p "$(dirname "$dst")"
      cp "$item" "$dst"
    fi
  done < <(awk -v pkg="$owner" '$1==pkg {sub(/^[^ ]+ +/, ""); print}' "$index" | grep '^/ucrt64/share/licenses/')
  case "${owner#mingw-w64-ucrt-x86_64-}" in
    fribidi) base=fribidi ;;
    glib2) base=glib2 ;;
    gettext-runtime|gettext) base=gettext ;;
    libiconv) base=libiconv ;;
    *) continue ;;
  esac
  version="$(pacman -Q "$owner" | awk '{print $2}' | tr -d '\r')"
  name="mingw-w64-$base-${version#*:}.src.tar.zst"
  for server in repo.msys2.org mirror.msys2.org; do
    url="https://$server/mingw/sources/$name"
    if curl -fsSL --retry 2 --proto '=https' --proto-redir '=https' "$url" -o "$sources/$name" &&
       tar -tf "$sources/$name" > /dev/null; then
      echo "$url" >> "$sources/origins.txt"
      break
    fi
    if [[ "$server" == mirror.msys2.org ]]; then exit 1; fi
  done
done
cp "$notices/providers.txt" "$sources/"
(cd "$sources" && sha256sum *.tar.* > SHA256SUMS)
