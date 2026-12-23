#!/usr/bin/env bash
# Build a small, private set of package transport DLLs in an MSYS2 UCRT64 shell.
set -euo pipefail
test "${MSYSTEM:-}" = UCRT64 || { echo "Use an MSYS2 UCRT64 shell" >&2; exit 2; }
root="$PWD/build/package-runtime"
mkdir -p "$root"
cd "$root"
prefix="$(cygpath -m "$root/prefix")"

fetch_source() {
  local project="$1" url="$2" digest="$3"
  curl --fail --silent --show-error --location --retry 3 --proto '=https' --proto-redir '=https' \
    "$url" -o "$project.tar.gz"
  echo "$digest  $project.tar.gz" | sha256sum --check -
  mkdir -p "src/$project"
  tar -xzf "$project.tar.gz" --strip-components=1 -C "src/$project"
}

fetch_source curl https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.gz \
  879678355aba249bff88332d297dae28c606dbd435720faa52d166c2abf15ef4
fetch_source libarchive https://github.com/libarchive/libarchive/releases/download/v3.8.12/libarchive-3.8.12.tar.gz \
  6f7a14d9988277aa115ef9b6c83a4aaae8e0ff0aa5861ed1e743dbd81f4d7454

common=(-G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_SHARED_LIBS=ON
        "-DCMAKE_INSTALL_PREFIX=$prefix" -DCMAKE_INSTALL_LIBDIR=lib)
cmake -S src/curl -B curl-build "${common[@]}" \
  -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DBUILD_STATIC_LIBS=OFF \
  -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
  -DCURL_USE_SCHANNEL=ON -DCURL_USE_OPENSSL=OFF -DUSE_NGHTTP2=OFF \
  -DCURL_USE_LIBSSH2=OFF -DCURL_USE_LIBPSL=OFF -DUSE_LIBIDN2=OFF \
  -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DCURL_ZLIB=OFF \
  -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON -DCURL_DISABLE_FTP=ON \
  -DCURL_DISABLE_SMTP=ON -DCURL_DISABLE_POP3=ON -DCURL_DISABLE_IMAP=ON
cmake --build curl-build --parallel 4
cmake --install curl-build --strip

cmake -S src/libarchive -B archive-build "${common[@]}" \
  -DENABLE_TEST=OFF -DENABLE_TAR=OFF -DENABLE_CPIO=OFF -DENABLE_CAT=OFF -DENABLE_UNZIP=OFF \
  -DENABLE_ZLIB=ON -DENABLE_OPENSSL=OFF -DENABLE_NETTLE=OFF -DENABLE_MBEDTLS=OFF \
  -DENABLE_MD=OFF -DENABLE_LIBB2=OFF -DENABLE_LZ4=OFF -DENABLE_LZO=OFF \
  -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF -DENABLE_BZip2=OFF -DENABLE_LIBXML2=OFF \
  -DENABLE_BSDXML=OFF -DENABLE_EXPAT=OFF -DENABLE_PCREPOSIX=OFF \
  -DENABLE_PCRE2POSIX=OFF -DENABLE_ICONV=OFF
cmake --build archive-build --parallel 4
cmake --install archive-build --strip
mkdir -p prefix/notices
cp src/curl/COPYING prefix/notices/curl.txt
cp src/libarchive/COPYING prefix/notices/libarchive.txt
ls -lh prefix/bin/*.dll
