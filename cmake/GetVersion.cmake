# The project version is the release version shown in the menu and handshake.
# Do not replace it with the previous Git tag, which would hide the 1.0.2 release.
set(PROJECT_VERSION "${CMAKE_PROJECT_VERSION}")
execute_process(
  COMMAND git -c safe.directory=${CMAKE_SOURCE_DIR} describe --tags
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
  OUTPUT_VARIABLE GIT_DESCRIBE
  RESULT_VARIABLE GIT_DESCRIBE_RESULT
  ERROR_QUIET
  OUTPUT_STRIP_TRAILING_WHITESPACE
)
if(GIT_DESCRIBE_RESULT EQUAL 0 AND NOT GIT_DESCRIBE STREQUAL "")
  string(REPLACE "-" ";" PROJECT_VERSION_LIST "${GIT_DESCRIBE}")
  list(GET PROJECT_VERSION_LIST 0 PROJECT_VERSION_PATCH)
  string(REPLACE "." ";" PROJECT_VERSION_LIST "${PROJECT_VERSION_PATCH}")
  list(LENGTH PROJECT_VERSION_LIST PROJECT_VERSION_LIST_LENGTH)
  if (${PROJECT_VERSION_LIST_LENGTH} LESS 3)
    set(PROJECT_VERSION_PATCH 0)
  else()
    list(GET PROJECT_VERSION_LIST 2 PROJECT_VERSION_PATCH)
  endif()
else()
  execute_process(
    COMMAND git -c safe.directory=${CMAKE_SOURCE_DIR} log --pretty=format:%h -1
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE PROJECT_VERSION_PATCH
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  if (DEFINED PROJECT_VERSION_PATCH AND NOT "${PROJECT_VERSION_PATCH}" STREQUAL "")
    # Keep the declared release version; the commit is only used for the build name.
  endif()
  set(PROJECT_VERSION_PATCH 0)
endif()

set(NATO_PHONETIC_ALPHABET
    "Alfa" "Bravo" "Charlie" "Delta" "Echo" "Foxtrot" "Golf" "Hotel"
    "India" "Juliett" "Kilo" "Lima" "Mike" "November" "Oscar" "Papa"
    "Quebec" "Romeo" "Sierra" "Tango" "Uniform" "Victor" "Whiskey"
    "Xray" "Yankee" "Zulu")
list(LENGTH NATO_PHONETIC_ALPHABET NATO_WORD_COUNT)
math(EXPR PATCH_INDEX "${PROJECT_VERSION_PATCH} % ${NATO_WORD_COUNT}")
list(GET NATO_PHONETIC_ALPHABET ${PATCH_INDEX} PROJECT_PATCH_WORD)

set(PROJECT_BUILD_NAME
    "Bolognese ${PROJECT_PATCH_WORD}"
    CACHE STRING "" FORCE)
set(PROJECT_TEAM "SpaghettiKart Team - HarbourMasters")

message("Spaghetti Kart version: ${PROJECT_VERSION} ${PROJECT_PATCH_WORD}")
