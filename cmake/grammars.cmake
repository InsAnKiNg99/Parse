# Fetch generated parser sources only. Never run upstream build scripts or generators.
include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
function(parse_grammar language version digest)
  set(name grammar_${language})
  FetchContent_Declare(${name}
    URL "https://codeload.github.com/tree-sitter/tree-sitter-${language}/tar.gz/refs/tags/v${version}"
    URL_HASH "SHA256=${digest}"
    TLS_VERIFY ON
    SOURCE_SUBDIR no-upstream-build)
  FetchContent_MakeAvailable(${name})
  set(root "${${name}_SOURCE_DIR}")
  add_library(${name} STATIC "${root}/src/parser.c")
  if(EXISTS "${root}/src/scanner.c")
    target_sources(${name} PRIVATE "${root}/src/scanner.c")
  endif()
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -w)
  endif()
  target_include_directories(${name} PRIVATE "${root}/src")
  target_link_libraries(parse_tree_sitter PUBLIC ${name})
  install(FILES "${root}/LICENSE" DESTINATION "share/parse/vendor/tree-sitter-${language}")
endfunction()

parse_grammar(python 0.23.6 630a0f45eccd9b69a66a07bf47d1568e96a9c855a2f30e0921c8af7121e8af96)
parse_grammar(javascript 0.23.1 fc5b8f5a491a6db33ca4854b044b89363ff7615f4291977467f52c1b92a0c032)
parse_grammar(json 0.24.8 acf6e8362457e819ed8b613f2ad9a0e1b621a77556c296f3abea58f7880a9213)
