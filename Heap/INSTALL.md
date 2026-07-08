# Building heap outside of OPENFLAME

```bash
mkdir build
cd build
cmake -DCMAKE_MODULE_PATH=$(pwd)/../../cmake/modules -DBUILD_TESTING=1 -DBUILD_DOCUMENTATION=1 ..
make
make test
make doc
```