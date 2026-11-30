import os

from conan import ConanFile
from conan.errors import ConanException, ConanInvalidConfiguration
from conan.tools.files import copy, get, replace_in_file
from conan.tools.microsoft import MSBuild, MSBuildToolchain, is_msvc


class Tpm2TssConan(ConanFile):
    name = "tpm2-tss"
    version = "4.1.3"
    license = "BSD-2-Clause"
    url = "https://github.com/tpm2-software/tpm2-tss"
    description = "TPM 2.0 software stack (Windows ESAPI and TBS transport)"
    settings = "os", "arch", "compiler", "build_type"
    requires = "openssl/3.6.3"
    default_options = {"openssl/*:shared": True}

    def validate(self):
        if self.settings.os != "Windows" or not is_msvc(self):
            raise ConanInvalidConfiguration("This recipe currently supports Windows MSVC only")
        if self.settings.arch not in ("x86", "x86_64"):
            raise ConanInvalidConfiguration("This recipe currently supports x86 and x86_64 only")
        if not self.dependencies["openssl"].options.shared:
            raise ConanInvalidConfiguration("tpm2-tss requires shared OpenSSL")

    def source(self):
        get(self,
            "https://codeload.github.com/tpm2-software/tpm2-tss/tar.gz/refs/tags/4.1.3",
            sha256="8a389bda64690910e7af7deaf64703a3faed416dc538c9c3e4f893f24893524d",
            filename="tpm2-tss.tar.gz",
            strip_root=True)

    def generate(self):
        MSBuildToolchain(self).generate()

    def build(self):
        openssl = self.dependencies["openssl"].package_folder
        for project in ("tss2-mu/tss2-mu.vcxproj", "tss2-sys/tss2-sys.vcxproj",
                        "tss2-esys/tss2-esys.vcxproj", "tss2-tcti/tss2-tctildr.vcxproj",
                        "tss2-tcti/tss2-tcti-tbs.vcxproj"):
            replace_in_file(self, os.path.join(self.build_folder, "src", *project.split("/")),
                            "MAXLOGLEVEL=6", "MAXLOGLEVEL=3")
        msbuild = MSBuild(self)
        command = msbuild.command("tpm2-tss.sln", targets=["tss2-esys", "tss2-tcti-tbs"])
        command += ' /p:OpenSslDir="{}" /p:OpenSslDir32Bit="{}"'.format(openssl, openssl)
        clang_path = self.conf.get("user.tpm2_tss:clang_path", default=None)
        if clang_path:
            toolset = MSBuildToolchain(self).toolset
            command += ' /p:PlatformToolset={} /p:CLToolExe=clang-cl.exe /p:CLToolPath="{}\\\\"'.format(
                toolset, clang_path)
        self.run(command)

    def package(self):
        copy(self, "*.h", os.path.join(self.source_folder, "include", "tss2"),
             os.path.join(self.package_folder, "include", "tss2"))
        for component in ("tss2-esys", "tss2-sys", "tss2-mu", "tss2-tctildr",
                          "tss2-tcti-tbs"):
            for extension, directory in ((".dll", "bin"), (".lib", "lib")):
                copied = copy(self, "*" + component + extension, self.build_folder,
                              os.path.join(self.package_folder, directory), keep_path=False)
                if len(copied) != 1:
                    raise ConanException("Expected one {}{}, found {}".format(
                        component, extension, len(copied)))
        copy(self, "LICENSE", self.source_folder, os.path.join(self.package_folder, "licenses"))

    def package_info(self):
        self.cpp_info.set_property("cmake_file_name", "tpm2-tss")
        self.cpp_info.set_property("cmake_target_name", "tpm2-tss::tpm2-tss")
        self.cpp_info.libs = ["tss2-esys", "tss2-sys", "tss2-mu", "tss2-tctildr",
                              "tss2-tcti-tbs"]

    def package_id(self):
        self.info.requires["openssl"].full_package_mode()
