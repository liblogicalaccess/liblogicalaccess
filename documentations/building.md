# Building

The library uses CMake, and [Conan 2](https://conan.io) for its dependencies. It needs a C++14 compiler.

## Requirements

**Linux** (Debian, Ubuntu):

```shell
sudo apt-get install build-essential cmake python3-pip libpcsclite-dev pcscd
pip3 install conan
conan profile detect
```

**Windows**: install Visual Studio with the C++ tools, CMake and Python, then:

```shell
pip install conan
conan profile detect
```

## Build the package

To use the library in another project:

```shell
git clone https://github.com/liblogicalaccess/liblogicalaccess.git
cd liblogicalaccess
conan create . --build=missing
```

The first build is long if Conan has to build the dependencies. Then see
[how to use the package](getting-started.md#add-the-library-to-your-project).

With `Can't have a dirty repository`, some files of the clone were changed: commit them, or use the
commands below.

## Work on the library

```shell
conan install . --build=missing
conan build .
```

This also builds the tests and the samples. No reader is needed to run the tests, but the PC/SC service must
be running:

```shell
ctest --test-dir build/Release --output-on-failure    # On Windows: ctest --test-dir build -C Release
```

## Options

| Option | Default | |
|---|---|---|
| `LLA_BUILD_PKCS` | On | Keys in a PKCS#11 token |
| `LLA_BUILD_RFIDEAS` | On | RF IDeas readers. Windows only, except ARM64. |
| `LLA_BUILD_LIBUSB` | Off | USB readers, with libusb |
| `LLA_BUILD_TPM` | Off | Keys in a TPM. Windows only, see [key storage](key-storage.md#windows-tpm-key-storage). |

For instance: `conan create . --build=missing -o "&:LLA_BUILD_PKCS=False"`

These ones are only for CMake:

| Option | Default | |
|---|---|---|
| `LLA_BUILD_PCSC` | On | PC/SC readers. Without them, the tests and the samples are not built. |
| `LLA_BUILD_KEYBOARD` | On | Readers that act as a keyboard. Windows only. |
| `LLA_BUILD_SAMPLES` | On | The samples |

## API reference

It is generated with [Doxygen](https://www.doxygen.nl):

```shell
cd documentations
doxygen Doxyfile
```

Open `documentations/doc/html/index.html`.
