![liblogicalaccess_logo](https://liblogicalaccess.com/images/lla_logo.png)
=============

[Homepage](https://liblogicalaccess.com) | 
[Wiki](https://github.com/liblogicalaccess/liblogicalaccess/wiki) |
[GitHub-Repository](https://github.com/liblogicalaccess/liblogicalaccess) | 
[Download binaries](https://github.com/liblogicalaccess/liblogicalaccess/releases) |
[Issue-Tracker](https://github.com/liblogicalaccess/liblogicalaccess/issues)

Welcome to the LibLogicalAccess project web page, an open source RFID library developed in C++ for Linux / Windows, also available on .NET C# with a [SWIG wrapper](https://github.com/liblogicalaccess/liblogicalaccess-swig).


  * Stable branch: master [![Build Status](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml/badge.svg?branch=master)](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml)
  * Development branch: develop [![Build Status](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml/badge.svg?branch=develop)](https://github.com/liblogicalaccess/liblogicalaccess/actions/workflows/build.yml)
  * Features branches: feature-*

How to install?
----------------
See [installation page](https://github.com/liblogicalaccess/liblogicalaccess/wiki/Install-LibLogicalAccess).


How to build?
----------------
See [build page](https://github.com/liblogicalaccess/liblogicalaccess/wiki/Build-Liblogicalaccess).

Windows TPM key storage
----------------

TPM support is optional and disabled by default. It requires a TPM 2.0 with
AES-CBC and `TPM2_EncryptDecrypt2`, access through Windows TBS, and a
pre-provisioned persistent symmetric key. TPM and Windows command support
varies; unsupported operations fail rather than falling back to software.

The local Conan 2 recipe builds tpm2-tss with Visual Studio's ClangCL tools:

```powershell
conan create .\recipes\tpm2-tss -pr default -o "openssl/*:shared=True" -o "openssl/*:no_asm=True"
conan install . -pr default -o "logicalaccess/*:LLA_BUILD_TPM=True" --build=missing
```

Use the same profile and OpenSSL options as the LLA build. Alternatively,
when Visual Studio's ClangCL toolset is unavailable but standalone clang-cl
is installed, pass `-c "user.tpm2_tss:clang_path=C:\Program Files\LLVM\bin"`
to `conan create`. Enable `LLA_BUILD_TPM` in CMake for non-Conan builds.
The five packaged TSS DLLs (`tss2-esys`, `tss2-sys`, `tss2-mu`,
`tss2-tctildr`, and `tss2-tcti-tbs`) and the existing OpenSSL DLL must be on
the application DLL search path; Windows provides TBS.

Configure `TPMKeyStorage` with a persistent handle, an expected TPM object
Name (including its two-byte hash algorithm identifier), or both, obtained
during trusted provisioning. With only a Name, LLA searches persistent TPM
objects and fails if multiple handles match; this requires permission to list
and read them. With both, LLA checks
that the handle refers to that Name. With only a handle, LLA cannot detect
replacement of the object at that handle; use a trusted Name when key identity
must be verified. Set a high-entropy key authorization at runtime
using `setAuthorization`; it is not serialized and must be supplied again after
deserialization. Do not put key bytes in the `Key` object. The backend does
not create, import, persist, delete, or export TPM keys. Windows user/machine
KSP scope does not apply to a raw TPM handle; TBS permissions and TPM object
authorization apply instead. AES-128 and AES-256 are supported, subject to
TPM capabilities. Operations issue one TPM command per AES block and may be
significantly slower than software AES.

By default, each operation connects to the TPM. To keep the connection open and
share one authorization between keys, add a `TPMKeyStorageContext` to the
contexts of the reader configuration, as for PKCS#11 below, and give its name
to `TPMKeyStorage::setContextName()`. The authorization of a context, set with
`TPMKeyStorageContext::setAuthorization`, is not serialized either. If the TPM
rejects an authorization, the context does not try it again until it is closed,
to avoid a TPM lockout.

AES-CBC operations use an authorization-bound HMAC session with parameter
encryption. Protect the authorization and the configured object Name: their
strength and trusted provisioning matter for this protection. TPM object
attributes and provisioning determine whether a key can be duplicated or
was previously exposed. TPM-backed AES does not keep derived keys or session
material inside the TPM: existing diversification and card protocol code may
materialize them in application memory. DES and TPM policy authorization are
not supported by this backend.

The optional `test_key_storage.tpm_aes_cbc_known_vector_when_configured`
integration test requires a **test-only** TPM AES-128 key containing
`2B7E151628AED2A6ABF7158809CF4F3C`. Set `LLA_TPM_TEST_HANDLE` (for example
`0x81010002`), `LLA_TPM_TEST_NAME` (hex TPM Name) and `LLA_TPM_TEST_AUTH`
(hex authorization bytes) before running the test. It does not provision or
delete keys and skips when these variables are absent. Do not use a production
key for this publicly known test vector.

To test ambiguous Name lookup, set `LLA_TPM_TEST_DUPLICATE_NAME` to the Name
of a test object persisted under multiple handles and `LLA_TPM_TEST_AUTH` to a
nonempty hex value. The test only lists and reads the objects.

SAM key storage
----------------

A `SAMKeyStorageContext` describes a SAM: type, reader and unlock key. It belongs
to the configuration of an ISO7816 reader unit, as for PKCS#11 below:

```cpp
auto sam = std::make_shared<SAMKeyStorageContext>();
sam->setSAMType("SAM_AV3");
sam->setSAMReaderName("My SAM reader");
sam->setSAMUnlockKey(unlockKey, 0);
readerUnit->getConfiguration()->getKeyStorageContexts()->add(sam);
```

This context is required by default: connecting to the reader fails if the SAM
cannot be used. Call `setRequired(false)` to only log the error. This setting
exists on all contexts, and is off by default for the other types.

To use several SAMs, give a name to the other contexts, and to their keys with
`SAMKeyStorage::setContextName()`. `setSAMChip()` on DESFire commands replaces
the SAM without a name, for these commands only.

The SAM settings of configurations saved by previous versions are loaded into a
context without a name. They are then saved in the new format, which previous
versions cannot read.

PKCS#11 key storage
----------------

`PKCSKeyStorage` uses an AES key that stays in a PKCS#11 token, such as an HSM.
It only holds the identifier of the key (`CKA_ID`) and the name of a
`PKCSKeyStorageContext`, which describes the token: library path, slot,
password and optional properties (environment variables for the library).

Contexts belong to the configuration of the reader unit. They are saved with
it, opened when connecting to the reader and closed when disconnecting:

```cpp
auto context = std::make_shared<PKCSKeyStorageContext>("hsm");
context->setLibraryPath("/usr/lib/libpkcs11-vendor.so");
context->setSlotId(0);
context->setPassword("1234");
readerUnit->getConfiguration()->getKeyStorageContexts()->add(context);

auto storage = std::make_shared<PKCSKeyStorage>();
storage->set_context_name("hsm");
storage->set_key_id({0x01, 0x02});
key->setKeyStorage(storage);
```

`setPassword()` saves the password **in clear text** with the configuration.
To provide it at runtime instead, call `setRuntimePassword()` each time the
configuration is loaded: this password is never saved.

To use a key without a reader, add the context to a
`KeyStorageContextRegistry` and call `bindKeyStorage(key, registry)`.

Sessions with the token stay open while a context uses them. Contexts with the
same library, slot and password share them. Several PKCS#11 libraries can be
used at the same time.

Key serialization
----------------

Key serialization writes key bytes only for computer-memory storage. For
reader, SAM, PKCS#11 and TPM storage, it writes an empty `Data` field while
preserving the storage configuration. Previously serialized key data can still
be read, but will not be written again for these storage types.
