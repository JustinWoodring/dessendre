# Sourced by the build, spatial tools and C++ checker with HERE set to Dessendre's root.
cpp_flags=(-std=c++26 -O2 -I"$HERE/include")
native_cpp_flags=("${cpp_flags[@]}" -march=native -I"$HERE/src")
