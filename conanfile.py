from conan import ConanFile
from conan.tools.cmake import CMakeToolchain, CMakeDeps, CMake, cmake_layout
from conan.tools.files import copy

class LLAConan(ConanFile):
    name = "logicalaccess"
    version = "3.8.1"
    license = "https://github.com/liblogicalaccess/liblogicalaccess/blob/develop/LICENSE"
    url = "https://github.com/liblogicalaccess/liblogicalaccess"
    description = "LLA RFID library"
    settings = "os", "compiler", "build_type", "arch"
    options = {'LLA_BUILD_PKCS': [True, False], 'LLA_BUILD_RFIDEAS': [True, False], 'LLA_BUILD_LIBUSB': [True, False], 'LLA_BUILD_TPM': [True, False]}
    default_options = { 'LLA_BUILD_PKCS': True, 'LLA_BUILD_LIBUSB': False, 'LLA_BUILD_RFIDEAS': True, 'LLA_BUILD_TPM': False }
    revision_mode = "scm"
    exports_sources = "plugins*", "src*", "include*", "CMakeLists.txt", "cmake*", "liblogicalaccess.config", "tests*", "samples*"
    
    def config_options(self):
        self.options['openssl'].shared = True
        self.options['gtest'].shared = True
        if self.settings.os == "Windows":
            self.options['openssl'].no_asm = True
            self.options['boost'].shared = False
            if self.settings.arch == 'armv8':
                # RF IDeas doesn't provide its library for ARM64.
                del self.options.LLA_BUILD_RFIDEAS
        else:
            self.options['boost'].shared = True
            del self.options.LLA_BUILD_RFIDEAS
       
    def requirements(self):
        self.requires('boost/1.91.0')
        self.requires('openssl/3.6.3')
        self.requires('nlohmann_json/3.12.0')
        self.requires('zlib/1.3.2')
        if self.options.LLA_BUILD_LIBUSB:
            self.requires('libusb/1.0.26')
        if self.options.LLA_BUILD_TPM:
            self.requires('tpm2-tss/4.1.3')
    
    def build_requirements(self):
        self.test_requires('gtest/1.15.0')

    def layout(self):
        cmake_layout(self)

    def generate(self):
        tc = CMakeToolchain(self)
        tc.variables['LLA_BUILD_TPM'] = bool(self.options.LLA_BUILD_TPM)
        if self.settings.os == 'Android':
            # Workaround to avoid conan passing -stdlib=libc++
            # to compiler. See https://github.com/conan-io/conan/issues/2856
            tc.variables['CONAN_LIBCXX'] = ''
            tc.variables['LLA_BOOST_ASIO_HAS_STD_STRING_VIEW'] = 1

        if self.options.LLA_BUILD_PKCS:
            tc.variables['LLA_BUILD_PKCS'] = True
        else:
            tc.variables['LLA_BUILD_PKCS'] = False
            
        if self.options.LLA_BUILD_LIBUSB:
            tc.variables['LLA_BUILD_LIBUSB'] = True
        else:
            tc.variables['LLA_BUILD_LIBUSB'] = False

        tc.variables['LIBLOGICALACCESS_VERSION_STRING'] = self.version
        tc.variables['LIBLOGICALACCESS_WINDOWS_VERSION'] = self.version.replace('.', ',') + ',0'
        tc.variables['TARGET_ARCH'] = self.settings.arch		

        if self.settings.os == "Windows":
            # For MSVC we need to restrict configuration type to avoid issues.
            tc.variables['CMAKE_CONFIGURATION_TYPES'] = self.settings.build_type
            tc.variables['LLA_BUILD_RFIDEAS'] = bool(self.options.get_safe('LLA_BUILD_RFIDEAS'))
        
        tc.generate()
        
        deps = CMakeDeps(self)
        deps.generate()

        if self.settings.os == "Windows":
            for dep in self.dependencies.values():
                if len(dep.cpp_info.libdirs) > 0:
                    copy(self, "*.dll", dep.cpp_info.libdirs[0], self.build_folder)

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        cmake = CMake(self)
        cmake.install()

    def package_info(self):
        if self.settings.os == 'Android':
            # For Android we only package a subsets of libraries.
            self.cpp_info.libs.append('logicalaccess')
            self.cpp_info.libs.append('llacommon')
            self.cpp_info.libs.append('logicalaccess-cryptolib')
            self.cpp_info.libs.append('iso7816readers')
            self.cpp_info.libs.append('alirocards')
            self.cpp_info.libs.append('globalplatformcards')
            self.cpp_info.libs.append('calypsocards')
            self.cpp_info.libs.append('cps3cards')
            self.cpp_info.libs.append('desfirecards')
            self.cpp_info.libs.append('mifarecards')
            self.cpp_info.libs.append('iso7816cards')
            self.cpp_info.libs.append('samavcards')
            self.cpp_info.libs.append('epasscards')
            self.cpp_info.libs.append('seoscards')
            self.cpp_info.libs.append('nedapmobileaccesscards')
            return

        if self.settings.os == 'Windows':
            # Those are some windows specific stuff.
            self.cpp_info.libs.append('keyboardreaders')
            if self.settings.arch == 'x86':
                self.cpp_info.libs.append('islogkbdhooklib32')
            else:
                self.cpp_info.libs.append('islogkbdhooklib64')
            
            if self.options.get_safe('LLA_BUILD_RFIDEAS'):
                self.cpp_info.libs.append('rfideasreaders')
        
        # Linux / Windows common plugins.
        self.cpp_info.libs.append('llacommon')
        self.cpp_info.libs.append('logicalaccess-cryptolib')
        self.cpp_info.libs.append('alirocards')
        self.cpp_info.libs.append('globalplatformcards')
        self.cpp_info.libs.append('calypsocards')
        self.cpp_info.libs.append('cps3cards')
        self.cpp_info.libs.append('deisterreaders')
        self.cpp_info.libs.append('desfirecards')
        self.cpp_info.libs.append('nedapmobileaccesscards')
        self.cpp_info.libs.append('elatecreaders')
        self.cpp_info.libs.append('em4102cards')
        self.cpp_info.libs.append('em4135cards')
        self.cpp_info.libs.append('felicacards')
        self.cpp_info.libs.append('generictagcards')
        self.cpp_info.libs.append('gunneboreaders')
        self.cpp_info.libs.append('icode1cards')
        self.cpp_info.libs.append('icode2cards')
        self.cpp_info.libs.append('indalacards')
        self.cpp_info.libs.append('infineonmydcards')
        self.cpp_info.libs.append('iso15693cards')
        self.cpp_info.libs.append('iso7816cards')
        self.cpp_info.libs.append('iso7816readers')
        self.cpp_info.libs.append('legicadvantcards')
        self.cpp_info.libs.append('legicprimecards')
        if self.options.LLA_BUILD_LIBUSB:
            self.cpp_info.libs.append('libusbreaders')
        self.cpp_info.libs.append('logicalaccess')
        self.cpp_info.libs.append('mifarecards')
        self.cpp_info.libs.append('mifarepluscards')
        self.cpp_info.libs.append('mifareultralightcards')
        self.cpp_info.libs.append('ok5553readers')
        self.cpp_info.libs.append('osdpreaders')
        self.cpp_info.libs.append('pcscreaders')
        self.cpp_info.libs.append('proxcards')
        self.cpp_info.libs.append('proxlitecards')
        self.cpp_info.libs.append('samavcards')
        self.cpp_info.libs.append('seoscards')
        self.cpp_info.libs.append('smartframecards')
        self.cpp_info.libs.append('stidstrreaders')
        self.cpp_info.libs.append('stmlri512cards')
        self.cpp_info.libs.append('tagitcards')
        self.cpp_info.libs.append('topazcards')
        self.cpp_info.libs.append('twiccards')
        self.cpp_info.libs.append('epasscards')
        self.cpp_info.libs.append('yubikeycards')

    def package_id(self):
        self.info.requires["boost"].full_package_mode()
        self.info.requires["openssl"].full_package_mode()
