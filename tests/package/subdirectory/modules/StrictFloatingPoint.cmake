# A file of the consumer's own (../CMakeLists.txt), which happens to have the
# name of a file of the library's project and stands in a directory of the
# consumer's CMAKE_MODULE_PATH. The library's project must not read it: it
# reads its own files by their paths. If it does, this line says so, and
# library.package_subdirectory fails.
set_property(GLOBAL APPEND PROPERTY shewchuk_subdirectory_consumer_modules_read StrictFloatingPoint)
