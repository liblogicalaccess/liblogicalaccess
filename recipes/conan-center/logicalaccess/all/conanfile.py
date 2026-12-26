import os

from conan import ConanFile
from conan.errors import ConanInvalidConfiguration
from conan.tools.build import check_min_cppstd
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.files import copy, get, rm, rmdir
from conan.tools.microsoft import is_msvc

required_conan_version = ">=2.0.9"


class LogicalAccessConan(ConanFile):
    name = "logicalaccess"
    description = "RFID, NFC and smart card library for physical access control"
    license = "LGPL-3.0-only"
    url = "https://github.com/conan-io/conan-center-index"
    homepage = "https://github.com/liblogicalaccess/liblogicalaccess"
    topics = ("rfid", "nfc", "smartcard", "desfire", "mifare", "osdp", "wiegand")
    # The readers and the cards are plugins, loaded at runtime.
    package_type = "shared-library"
    settings = "os", "arch", "compiler", "build_type"
    options = {
        "with_pcsc": [True, False],
        "with_pkcs11": [True, False],
        "with_libusb": [True, False],
    }
    default_options = {
        "with_pcsc": True,
        "with_pkcs11": True,
        "with_libusb": False,
        # OpenSSL objects are passed between the libraries of this package.
        "openssl/*:shared": True,
    }

    def layout(self):
        cmake_layout(self, src_folder="src")

    def requirements(self):
        # Used in the public headers.
        self.requires("boost/1.91.0", transitive_headers=True, transitive_libs=True)
        self.requires("openssl/[>=3 <4]", transitive_headers=True, transitive_libs=True)
        self.requires("nlohmann_json/3.12.0", transitive_headers=True)
        self.requires("zlib/[>=1.2.11 <2]")
        if self.options.with_pcsc and self.settings.os == "Linux":
            # winscard.h is used in the public headers. Windows has its own.
            self.requires("pcsc-lite/system", transitive_headers=True)
        if self.options.with_libusb:
            self.requires("libusb/1.0.26")

    def validate(self):
        check_min_cppstd(self, 14)
        if self.settings.os not in ("Windows", "Linux"):
            raise ConanInvalidConfiguration(f"{self.ref} only supports Windows and Linux")
        if self.settings.os == "Windows" and not is_msvc(self):
            raise ConanInvalidConfiguration(f"{self.ref} only supports MSVC on Windows")
        if not self.dependencies["openssl"].options.shared:
            raise ConanInvalidConfiguration(f"{self.ref} requires -o openssl/*:shared=True")
        if self.dependencies["boost"].options.get_safe("without_filesystem"):
            raise ConanInvalidConfiguration(f"{self.ref} requires boost with filesystem")

    def source(self):
        get(self, **self.conan_data["sources"][self.version], strip_root=True)

    def generate(self):
        tc = CMakeToolchain(self)
        tc.cache_variables["BUILD_TESTING"] = "OFF"
        tc.cache_variables["LLA_BUILD_SAMPLES"] = False
        tc.cache_variables["LLA_BUILD_PCSC"] = bool(self.options.with_pcsc)
        tc.cache_variables["LLA_BUILD_LIBUSB"] = bool(self.options.with_libusb)
        tc.cache_variables["LLA_BUILD_PKCS"] = bool(self.options.with_pkcs11)
        # Its dependency is not on ConanCenter.
        tc.cache_variables["LLA_BUILD_TPM"] = False
        # They contain code with another license.
        tc.cache_variables["LLA_BUILD_KEYBOARD"] = False
        tc.cache_variables["LLA_BUILD_RFIDEAS"] = False
        tc.cache_variables["LIBLOGICALACCESS_VERSION_STRING"] = self.version
        tc.cache_variables["LIBLOGICALACCESS_WINDOWS_VERSION"] = self.version.replace(".", ",") + ",0"
        tc.cache_variables["TARGET_ARCH"] = str(self.settings.arch)
        tc.generate()

        deps = CMakeDeps(self)
        # Instead of the FindPCSCLite.cmake of the library.
        deps.set_property("pcsc-lite", "cmake_find_mode", "both")
        deps.set_property("pcsc-lite", "cmake_file_name", "PCSCLite")
        deps.set_property("pcsc-lite", "cmake_target_name", "PCSCLite::PCSCLite")
        deps.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        copy(self, "LICENSE", self.source_folder, os.path.join(self.package_folder, "licenses"))
        cmake = CMake(self)
        cmake.install()
        rmdir(self, os.path.join(self.package_folder, "pdb"))
        rm(self, "*.pdb", self.package_folder, recursive=True)

    def package_info(self):
        readers = ["deister", "elatec", "gunnebo", "iso7816", "ok5553", "osdp", "stidstr"]
        if self.options.with_pcsc:
            readers.insert(0, "pcsc")
        if self.options.with_libusb:
            readers.insert(0, "libusb")
        cards = [
            "aliro", "calypso", "cps3", "desfire", "em4102", "em4135", "epass", "felica", "generictag", "globalplatform", "icode1",
            "icode2", "indala", "infineonmyd", "iso15693", "iso7816", "legicadvant", "legicprime",
            "mifare", "mifareplus", "mifareultralight", "nedapmobileaccess", "prox", "proxlite", "samav",
            "seos", "smartframe", "stmlri512", "tagit", "topaz", "twic", "yubikey",
        ]
        self.cpp_info.libs = (
            [f"{reader}readers" for reader in readers]
            + [f"{card}cards" for card in cards]
            + ["logicalaccess", "logicalaccess-cryptolib", "llacommon"]
        )
        self.cpp_info.resdirs = ["res"]
        self.cpp_info.requires = [
            "boost::headers", "boost::filesystem", "openssl::crypto", "openssl::ssl",
            "nlohmann_json::nlohmann_json", "zlib::zlib",
        ]
        if self.options.with_pcsc and self.settings.os == "Linux":
            self.cpp_info.requires.append("pcsc-lite::pcsc-lite")
        if self.options.with_libusb:
            self.cpp_info.requires.append("libusb::libusb")
        if self.settings.os == "Linux":
            self.cpp_info.system_libs = ["dl", "pthread"]
        elif self.options.with_pcsc:
            self.cpp_info.system_libs = ["winscard"]
