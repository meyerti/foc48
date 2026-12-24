set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)

# sila_cxx is only ever built for the FOC48SilaServer release binary, and a
# Debug + Release build of protobuf and gRPC takes hours on a 16 GB machine
# (cl.exe runs out of memory with the default -j).  Release only.
set(VCPKG_BUILD_TYPE release)
