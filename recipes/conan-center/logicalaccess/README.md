# Recipe for ConanCenter

Recipe to submit to [conan-center-index](https://github.com/conan-io/conan-center-index).
It is not the recipe used for the development of the library: that one is `conanfile.py`, at the
root of the repository.

ConanCenter recipes can only depend on other ConanCenter recipes. `pcsc-lite/system` is needed first,
for PC/SC on Linux (`with_pcsc` option): see the pull request
[31252](https://github.com/conan-io/conan-center-index/pull/31252).

Compared to `conanfile.py`, there is no TPM: `tpm2-tss` has no recipe. The keyboard (GPL hook) and
RF IDeas (vendor header) plugins are left out because of their licenses.

To submit it:

1. Check that `pcsc-lite/system` is on ConanCenter.
2. Publish a release which has the `LLA_BUILD_PCSC`, `LLA_BUILD_KEYBOARD` and `LLA_BUILD_SAMPLES`
   CMake options. 3.8.1 does not.
3. Set its version in `config.yml` and `all/conandata.yml`, with the SHA-256 of the archive.
4. Run `conan create all --version <version> --build=missing` on Windows and Linux.
5. Copy this folder, without this file, to `recipes/logicalaccess` in a fork of
   conan-center-index and open the pull request.
