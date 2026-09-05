// RUN npx bitmake build

const prefix = "/package";
const destDir = "${binaryRoot}";
const devPrefix = "${binaryRoot}/devtool";
const environment = {
  PATH: [ devPrefix + "/bin" ],
  NOCONFIGURE: 1,
};

export default {
  "utility:m4": {
    sourceUrl: "https://ftp.gnu.org/gnu/m4/m4-1.4.19.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    environment: { ...environment, CFLAGS: "-g -O2 -std=gnu17" },
  },
  "utility:autoconf": {
    depends: [ "utility:m4" ],
    sourceUrl: "https://ftp.gnu.org/gnu/autoconf/autoconf-2.71.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    environment,
  },
  "utility:automake": {
    depends: [ "utility:autoconf" ],
    sourceUrl: "https://ftp.gnu.org/gnu/automake/automake-1.16.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    environment,
  },
  "utility:libtool": {
    depends: [ "utility:m4" ],
    sourceUrl: "https://ftp.gnu.org/gnu/libtool/libtool-2.4.7.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    environment,
  },
  "utility:gettext": {
    sourceUrl: "https://ftp.gnu.org/gnu/gettext/gettext-0.22.5.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    environment,
  },
  "utility:zlib": {
    sourceUrl: "https://www.zlib.net/fossils/zlib-1.3.2.tar.gz",
    action: "configure",
    variables: {
      prefix: devPrefix,
    },
    features: [
      "static",
    ],
    environment,
  },
  "utility:openssl": {
    depends: [ "utility:zlib" ],
    sourceUrl: "https://github.com/openssl/openssl/releases/download/openssl-3.4.0/openssl-3.4.0.tar.gz",
    action: [
      {
        action: "process",
        command: "./Configure",
        args: [
          "zlib",
          "threads",
          "no-shared",
          "no-legacy",
          "no-apps",
          "no-docs",
          "no-tests",
          `--prefix=${devPrefix}`,
          `--openssldir=${devPrefix}/etc/ssl`,
          `--with-zlib-include=${devPrefix}/include`,
          `--with-zlib-lib=${devPrefix}/lib`,
          "--libdir=lib",
        ],
      },
      {
        action: "make",
        args: [ "install" ],
      },
    ],
    binaryDir: "${sourceDir}",
    environment,
  },
  "utility:curl": {
    depends: [ "utility:openssl", "utility:zlib" ],
    sourceUrl: "https://github.com/curl/curl/releases/download/curl-8_23_0/curl-8.23.0.tar.gz",
    action: "cmake",
    cacheVariables: {
      CMAKE_PREFIX_PATH: devPrefix,
      CMAKE_INSTALL_PREFIX: devPrefix,
      CURL_USE_OPENSSL: true,
      CURL_ZLIB: true,
      CURL_USE_LIBPSL: false,
    },
    environment,
  },
  "bundle:zlib": {
    sourceUrl: "https://www.zlib.net/fossils/zlib-1.3.2.tar.gz",
    action: "configure",
    variables: {
      prefix,
    },
    features: [
      "static",
    ],
    environment,
    destDir,
  },
  "bundle:openssl": {
    depends: [ "bundle:zlib" ],
    sourceUrl: "https://github.com/openssl/openssl/releases/download/openssl-3.4.0/openssl-3.4.0.tar.gz",
    action: [
      {
        action: "process",
        command: "./Configure",
        args: [
          "zlib",
          "threads",
          "no-shared",
          "no-legacy",
          "no-apps",
          "no-docs",
          "no-tests",
          `--prefix=${prefix}`,
          `--openssldir=${prefix}/etc/ssl`,
          "--with-zlib-include=" + destDir + `${prefix}/include`,
          "--with-zlib-lib=" + destDir + `${prefix}/lib`,
          "--libdir=lib",
        ],
      },
      {
        action: "make",
        args: [ "install" ],
      },
    ],
    binaryDir: "${sourceDir}",
    environment,
    destDir,
  },
  "bundle:civetweb": {
    depends: [ "bundle:zlib", "bundle:openssl" ],
    sourceUrl: "https://github.com/civetweb/civetweb/archive/refs/tags/v1.16.tar.gz",
    action: "cmake",
    cacheVariables: {
      CMAKE_POLICY_VERSION_MINIMUM: "3.5",
      CMAKE_PREFIX_PATH: destDir + prefix,
      CMAKE_INSTALL_PREFIX: prefix,
      BUILD_SHARED_LIBS: false,
      BUILD_TESTING: false,
      CIVETWEB_ENABLE_ASAN: false,
      CIVETWEB_BUILD_TESTING: false,
      CIVETWEB_ENABLE_SERVER_EXECUTABLE: false,
      CIVETWEB_ENABLE_WEBSOCKETS: true,
      CIVETWEB_ENABLE_ZLIB: true,
    },
    environment,
    destDir,
  },
  "bundle:jansson": {
    sourceUrl: "https://github.com/akheron/jansson/releases/download/v2.15.0/jansson-2.15.0.tar.gz",
    action: "cmake",
    cacheVariables: {
      CMAKE_PREFIX_PATH: destDir + prefix,
      CMAKE_INSTALL_PREFIX: prefix,
      JANSSON_BUILD_SHARED_LIBS: false,
      JANSSON_BUILD_DOCS: false,
      JANSSON_EXAMPLES: false,
    },
    environment,
    destDir,
  },
  "bundle:libpostal": {
    depends: [ "utility:autoconf", "utility:automake", "utility:libtool", "utility:curl" ],
    sourceUrl: "https://github.com/openvenues/libpostal/archive/refs/tags/v1.1.tar.gz",
    action: "configure",
    preAction: {
      action: "process",
      command: "./bootstrap.sh",
      binaryDir: "${sourceDir}",
    },
    postAction: {
      action: "process",
      command: "${binaryDir}/src/libpostal_data",
      args: [ "download", "all", destDir + prefix + "/share/libpostal" ],
    },
    variables: {
      prefix: prefix,
      datadir: prefix + "/share",
    },
    features: [
      "disable-data-download",
    ],
    environment: {
      ...environment,
      // GCC 14+ rejects a mismatch between identical structs in libpostal.c
      CFLAGS: "-g -O2 -Wno-error=incompatible-pointer-types",
    },
    destDir,
  },
  "bundle:libnetq": {
    depends: [ "bundle:zlib", "bundle:openssl", "bundle:jansson", "bundle:civetweb" ],
    sourceUrl: "https://github.com/libnetq/libnetq/archive/refs/tags/v1.2.0.tar.gz",
    action: "cmake",
    cacheVariables: {
      CMAKE_PREFIX_PATH: destDir + prefix,
      CMAKE_INSTALL_PREFIX: prefix,
      LNQ_LIBRARY_TYPE: "SHARED",
      LNQ_WITH_ZLIB: true,
      LNQ_WITH_OPENSSL: true,
      LNQ_JSON_BACKEND: "JANSSON",
      LNQ_WITH_CIVETWEB: true,
    },
    environment,
    destDir,
  },
  "bundle:output": {
    depends: [ "bundle:libnetq", "bundle:libpostal" ],
    action: "cmake",
    cacheVariables: {
      CMAKE_MODULE_PATH: destDir + `${prefix}/share/libnetq/cmake`,
      CMAKE_PREFIX_PATH: destDir + prefix,
      CMAKE_INSTALL_PREFIX: prefix,
      POSTEXP_BASE_URL: "/",
    },
    sourceDir: "${sourceRoot}",
    environment,
    destDir,
    buildType: "Debug",
    rebuild: true,
  },
};
