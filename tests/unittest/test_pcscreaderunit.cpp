/**
 * \file test_pcscreaderunit.cpp
 * \brief Characterization tests for PCSCReaderUnit.
 *
 * Records the observable behaviour of PCSCReaderUnit (objects built by createChip() for every card type and
 * reader type, proxy delegation, and optionally a real reader), so that a refactor can be compared with the
 * previous code: each test writes its report to pcscreaderunit_report.<section>.txt in the build tree
 * (LLA_PCSCREADERUNIT_REPORT_DIR, set by CMake to <build>/tests/unittest/pcscreaderunit_reports, which git
 * ignores); compare the reports of two builds.
 *
 * The hardware test is disabled by default (a PC/SC reader must be connected): run it with
 * --gtest_also_run_disabled_tests.
 */

#include <gtest/gtest.h>

#include <logicalaccess/plugins/readers/pcsc/pcscreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderprovider.hpp>
#include <logicalaccess/plugins/readers/pcsc/pcscreaderunitconfiguration.hpp>
#include <logicalaccess/plugins/readers/pcsc/readercardadapters/pcscreadercardadapter.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/acsacr1222lreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/acsacrreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/cherryreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/id3readerunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/omnikeylanxx21readerunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/omnikeyxx21readerunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/omnikeyxx22readerunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/omnikeyxx25readerunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/scmreaderunit.hpp>
#include <logicalaccess/plugins/readers/pcsc/readers/springcardreaderunit.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/desfireiso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav1iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav2iso7816commands.hpp>
#include <logicalaccess/plugins/readers/iso7816/commands/samav3iso7816commands.hpp>
#include <logicalaccess/cards/samchip.hpp>
#include <logicalaccess/dynlibrary/librarymanager.hpp>
#include <logicalaccess/cards/chip.hpp>
#include <logicalaccess/cards/commands.hpp>
#include <logicalaccess/cards/readercardadapter.hpp>
#include <logicalaccess/readerproviders/datatransport.hpp>
#include <logicalaccess/bufferhelper.hpp>

#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/xml_parser.hpp>

#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

using namespace logicalaccess;

namespace
{
/**
 * \brief Reads PCSCReaderUnit / ReaderUnit internals (protected) without changing the class.
 */
struct Peek : PCSCReaderUnit
{
    Peek() = delete;

    static std::shared_ptr<PCSCReaderUnit> proxy(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_proxyReaderUnit);
    }
    static std::shared_ptr<ReaderUnitConfiguration> config(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_readerUnitConfig);
    }
    static std::shared_ptr<Chip> insertedChip(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_insertedChip);
    }
    static std::shared_ptr<SAMChip> samChip(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_sam_chip);
    }
    static std::shared_ptr<ISO7816ReaderUnit> samReaderUnit(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_sam_readerunit);
    }
    static std::shared_ptr<LCDDisplay> lcd(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_lcdDisplay);
    }
    static std::shared_ptr<LEDBuzzerDisplay> ledBuzzer(const PCSCReaderUnit &u)
    {
        return u.*(&Peek::d_ledBuzzerDisplay);
    }
    static std::shared_ptr<SAMChip> call_getSAMChip(PCSCReaderUnit &u)
    {
        return (u.*(&Peek::getSAMChip))();
    }
    static void call_setSAMChip(PCSCReaderUnit &u, std::shared_ptr<SAMChip> t)
    {
        (u.*(&Peek::setSAMChip))(t);
    }
    static std::shared_ptr<ISO7816ReaderUnit> call_getSAMReaderUnit(PCSCReaderUnit &u)
    {
        return (u.*(&Peek::getSAMReaderUnit))();
    }
    static void call_setSAMReaderUnit(PCSCReaderUnit &u, std::shared_ptr<ISO7816ReaderUnit> t)
    {
        (u.*(&Peek::setSAMReaderUnit))(t);
    }
    static void call_setSingleChip(PCSCReaderUnit &u, std::shared_ptr<Chip> c)
    {
        (u.*(&Peek::setSingleChip))(c);
    }
    static std::shared_ptr<ResultChecker> defaultResultChecker(const PCSCReaderUnit &u)
    {
        return (u.*(&Peek::createDefaultResultChecker))();
    }
};

/**
 * \brief A plain PCSCReaderUnit reporting any reader type, to reach every branch that depends on it.
 */
class TypedReaderUnit : public PCSCReaderUnit
{
  public:
    explicit TypedReaderUnit(PCSCReaderUnitType type)
        : PCSCReaderUnit("Typed test reader")
        , type_(type)
    {
    }

    PCSCReaderUnitType getPCSCType() const override
    {
        return type_;
    }

  private:
    PCSCReaderUnitType type_;
};

/**
 * \brief Gives stable labels to object identities, so reports from two builds can be compared.
 */
class Ids
{
  public:
    /**
     * Objects are kept alive: a freed address reused by a new object would otherwise get the old label.
     */
    template <typename T>
    std::string operator()(const std::shared_ptr<T> &object, const std::string &kind)
    {
        if (object)
            keepAlive_.push_back(object);
        return (*this)(static_cast<const void *>(object.get()), kind);
    }

    std::string operator()(const void *p, const std::string &kind)
    {
        if (p == nullptr)
            return "null";
        auto it = labels_.find(p);
        if (it != labels_.end())
            return it->second;
        std::string label = kind + "#" + std::to_string(labels_.size());
        labels_[p] = label;
        return label;
    }

  private:
    std::map<const void *, std::string> labels_;
    std::vector<std::shared_ptr<void>> keepAlive_;
};

template <typename T>
std::string typeName(const std::shared_ptr<T> &p)
{
    return p ? typeid(*p).name() : "null";
}

std::ostream &report()
{
    static std::ostringstream out;
    return out;
}

void startReport()
{
    static_cast<std::ostringstream &>(report()).str(std::string());
}

void flushReport(const std::string &section)
{
    // Written in the build tree, never in the source tree, so a report can't be added to git by mistake.
    std::ofstream file(std::string(LLA_PCSCREADERUNIT_REPORT_DIR) + "/pcscreaderunit_report." + section + ".txt",
                       std::ios::binary);
    EXPECT_TRUE(file.is_open()) << "cannot write the report to " << LLA_PCSCREADERUNIT_REPORT_DIR;
    file << static_cast<std::ostringstream &>(report()).str();
    static_cast<std::ostringstream &>(report()).str(std::string());
}

/**
 * \brief Writes the section report even when the test stops on an unexpected exception.
 */
struct ReportSection
{
    explicit ReportSection(std::string name)
        : name_(std::move(name))
    {
        startReport();
    }
    ~ReportSection()
    {
        flushReport(name_);
    }
    std::string name_;
};

std::string guarded(const std::function<std::string()> &fct)
{
    try
    {
        return fct();
    }
    catch (const std::exception &e)
    {
        return std::string("EXCEPTION ") + typeid(e).name() + ": " + e.what();
    }
}

std::string describeChip(Ids &ids, const std::shared_ptr<PCSCReaderUnit> &reader,
                         const std::shared_ptr<Chip> &chip)
{
    std::ostringstream o;
    if (!chip)
        return "chip=null";

    o << "chip=" << typeName(chip) << " cardType=" << chip->getCardType()
      << " generic=" << chip->getGenericCardType() << " id=" << ids(chip, "chip");

    auto commands = chip->getCommands();
    o << " | commands=" << typeName(commands) << " " << ids(commands, "cmd");
    if (!commands)
        return o.str();

    o << " cmd.chip==chip=" << (commands->getChip() == chip);
    auto rca = commands->getReaderCardAdapter();
    o << " | rca=" << typeName(rca) << " " << ids(rca, "rca");
    o << " isDefaultRCA=" << (rca && rca == reader->getDefaultReaderCardAdapter());
    if (rca)
    {
        auto rc = rca->getResultChecker();
        o << " | checker=" << typeName(rc) << " " << ids(rc, "checker");
        auto dt = rca->getDataTransport();
        o << " | transport=" << typeName(dt) << " " << ids(dt, "dt");
        if (dt)
            o << " dt.reader=" << ids(dt->getReaderUnit(), "reader");
    }

    if (auto desfire = std::dynamic_pointer_cast<DESFireISO7816Commands>(commands))
        o << " | desfire.sam=" << ids(desfire->getSAMChip(), "sam");
    if (auto sam1 = std::dynamic_pointer_cast<SAMAV1ISO7816Commands>(commands))
        o << " | samav1.crypto=" << typeName(sam1->getCrypto()) << " " << ids(sam1->getCrypto(), "crypto");
    if (auto sam2 = std::dynamic_pointer_cast<SAMAV2ISO7816Commands>(commands))
        o << " | samav2.crypto=" << typeName(sam2->getCrypto()) << " " << ids(sam2->getCrypto(), "crypto");
    if (auto sam3 = std::dynamic_pointer_cast<SAMAV3ISO7816Commands>(commands))
        o << " | samav3.crypto=" << typeName(sam3->getCrypto()) << " " << ids(sam3->getCrypto(), "crypto");

    return o.str();
}

std::string describeDefaultAdapter(Ids &ids, const std::shared_ptr<PCSCReaderUnit> &reader)
{
    std::ostringstream o;
    auto rca = reader->getDefaultReaderCardAdapter();
    o << "defaultRCA=" << typeName(rca) << " " << ids(rca, "rca");
    if (rca)
    {
        o << " checker=" << typeName(rca->getResultChecker()) << " " << ids(rca->getResultChecker(), "checker");
        auto dt = rca->getDataTransport();
        o << " transport=" << typeName(dt) << " " << ids(dt, "dt");
        if (dt)
            o << " dt.reader=" << ids(dt->getReaderUnit(), "reader");
    }
    return o.str();
}

std::vector<std::string> cardTypes()
{
    std::vector<std::string> types = LibraryManager::getInstance()->getAvailableCards();
    // Names used by PCSCReaderUnit itself, or that must not crash.
    const char *const extra[] = {"GENERIC_T_CL", "GENERIC_T_CL_A", "GENERIC_T_CL_B",
                                 "MifarePlus_SL0_2K", "MifarePlus_SL0_4K", "MifarePlus_SL1_2K",
                                 "MifarePlus_SL1_4K", "MifarePlus_SL3_2K", "MifarePlus_SL3_4K",
                                 "MifarePlusS", "MifarePlusX", "SAM_AV1", "SAM_AV2", "SAM_AV3",
                                 "UNKNOWN", "NotARealCardType", ""};
    for (const char *name : extra)
    {
        if (std::find(types.begin(), types.end(), name) == types.end())
            types.push_back(name);
    }
    std::sort(types.begin(), types.end());
    return types;
}

struct ReaderFactory
{
    std::string label;
    std::function<std::shared_ptr<PCSCReaderUnit>()> create;
};

std::vector<ReaderFactory> readerFactories()
{
    std::vector<ReaderFactory> factories;
    for (int t = PCSC_RUT_DEFAULT; t <= PCSC_RUT_OMNIKEY_XX23; ++t)
    {
        factories.push_back({"Typed(" + std::to_string(t) + ")", [t]() {
                                 return std::shared_ptr<PCSCReaderUnit>(
                                     std::make_shared<TypedReaderUnit>(static_cast<PCSCReaderUnitType>(t)));
                             }});
    }
    factories.push_back({"PCSCReaderUnit", []() { return std::make_shared<PCSCReaderUnit>("Plain test reader"); }});
    factories.push_back({"OmnikeyXX21", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<OmnikeyXX21ReaderUnit>("OMNIKEY CardMan 5x21-CL 0")); }});
    factories.push_back({"OmnikeyLANXX21", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<OmnikeyLANXX21ReaderUnit>("OMNIKEY CardMan 5x21 LAN 0")); }});
    factories.push_back({"OmnikeyXX22", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<OmnikeyXX22ReaderUnit>("OMNIKEY 5022 0")); }});
    factories.push_back({"OmnikeyXX25", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<OmnikeyXX25ReaderUnit>("OMNIKEY CardMan 5x25 0")); }});
    factories.push_back({"SCM", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<SCMReaderUnit>("SCL01x Contactless 0")); }});
    factories.push_back({"Cherry", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<CherryReaderUnit>("Cherry test 0")); }});
    factories.push_back({"SpringCard", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<SpringCardReaderUnit>("SpringCard test 0")); }});
    factories.push_back({"ACSACR", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<ACSACRReaderUnit>("ACS ACR122 0")); }});
    factories.push_back({"ACSACR1222L", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<ACSACR1222LReaderUnit>("ACS ACR1222 3S PICC Reader PICC 0")); }});
    factories.push_back({"ID3", []() { return std::shared_ptr<PCSCReaderUnit>(std::make_shared<ID3ReaderUnit>("id3 Semiconductors test 0")); }});
    return factories;
}

std::string describeReaderState(Ids &ids, const std::shared_ptr<PCSCReaderUnit> &u)
{
    // Every value is read on its own: an accessor that throws is recorded without hiding the others.
    std::ostringstream o;
    auto field = [&o](const char *name, const std::function<std::string()> &value) {
        o << " " << name << "=" << guarded(value);
    };
    auto id = [&ids](const auto &object, const char *kind) { return [&ids, object, kind]() { return ids(object(), kind); }; };

    o << "  type=" << typeName(u);
    field("name", [&]() { return "'" + u->getName() + "'"; });
    field("connectedName", [&]() { return "'" + u->getConnectedName() + "'"; });
    field("pcscType", [&]() { return std::to_string(u->getPCSCType()); });
    field("isConnected", [&]() { return std::to_string(u->isConnected()); });
    o << "\n  member:";
    field("proxy", id([&]() { return Peek::proxy(*u); }, "reader"));
    field("config", [&]() { return typeName(Peek::config(*u)) + " " + ids(Peek::config(*u), "config"); });
    field("insertedChip", id([&]() { return Peek::insertedChip(*u); }, "chip"));
    field("sam", id([&]() { return Peek::samChip(*u); }, "sam"));
    field("samReader", id([&]() { return Peek::samReaderUnit(*u); }, "reader"));
    field("lcd", id([&]() { return Peek::lcd(*u); }, "lcd"));
    field("led", id([&]() { return Peek::ledBuzzer(*u); }, "led"));
    o << "\n  get:";
    field("proxy", id([&]() { return u->getProxyReaderUnit(); }, "reader"));
    field("config", id([&]() { return u->getConfiguration(); }, "config"));
    field("pcscConfig", id([&]() { return u->getPCSCConfiguration(); }, "config"));
    field("singleChip", id([&]() { return u->getSingleChip(); }, "chip"));
    field("chipList", [&]() { return std::to_string(u->getChipList().size()); });
    field("rca", id([&]() { return u->getReaderCardAdapter("Mifare1K"); }, "rca"));
    field("defaultRCA", id([&]() { return u->getDefaultReaderCardAdapter(); }, "rca"));
    field("defaultPCSCRCA", id([&]() { return u->getDefaultPCSCReaderCardAdapter(); }, "rca"));
    field("checker", [&]() { return typeName(Peek::defaultResultChecker(*u)); });
    field("provider", id([&]() { return u->getReaderProvider(); }, "provider"));
    field("pcscProvider", id([&]() { return u->getPCSCReaderProvider(); }, "provider"));
    field("lcd", id([&]() { return u->getLCDDisplay(); }, "lcd"));
    field("led", id([&]() { return u->getLEDBuzzerDisplay(); }, "led"));
    field("sam", id([&]() { return Peek::call_getSAMChip(*u); }, "sam"));
    field("samReader", id([&]() { return Peek::call_getSAMReaderUnit(*u); }, "reader"));
    field("technos", [&]() { return std::to_string(u->getCardTechnologies()); });
    field("atr", [&]() { return BufferHelper::getHex(u->getATR()); });
    field("cardType", [&]() { return u->getCardType(); });
    o << "\n ";
    field("activeProtocol", [&]() { return std::to_string(u->getActiveProtocol()); });
    field("shareMode", [&]() { return std::to_string(u->getShareMode()); });
    o << "\n";
    return o.str();
}

std::string describeReaderAndProxy(Ids &ids, const std::shared_ptr<PCSCReaderUnit> &u)
{
    std::string s = " outer:\n" + describeReaderState(ids, u);
    if (auto proxy = Peek::proxy(*u))
        s += " proxy:\n" + describeReaderState(ids, proxy);
    return s;
}

std::string serialized(const std::shared_ptr<PCSCReaderUnit> &u)
{
    boost::property_tree::ptree tree;
    u->serialize(tree);
    std::ostringstream xml;
    boost::property_tree::write_xml(xml, tree);
    return xml.str();
}
} // namespace

TEST(test_pcscreaderunit, create_chip_matrix_fresh_reader)
{
    ReportSection section("matrix_fresh");
    const auto types = cardTypes();
    for (const auto &factory : readerFactories())
    {
        for (const auto &type : types)
        {
            Ids ids;
            auto reader = factory.create();
            ids(reader, "reader");
            std::string chip = guarded([&]() { return describeChip(ids, reader, reader->createChip(type)); });
            report() << factory.label << " x '" << type << "': " << chip << "\n    "
                     << describeDefaultAdapter(ids, reader) << "\n";
        }
    }
    SUCCEED();
}

TEST(test_pcscreaderunit, create_chip_matrix_same_reader)
{
    ReportSection section("matrix_same");
    // One reader for every card: createChip() changes the default adapter, so later results depend on earlier ones.
    const auto types = cardTypes();
    for (const auto &factory : readerFactories())
    {
        Ids ids;
        auto reader = factory.create();
        ids(reader, "reader");
        for (const auto &type : types)
        {
            std::string chip = guarded([&]() { return describeChip(ids, reader, reader->createChip(type)); });
            report() << factory.label << " x '" << type << "': " << chip << "\n    "
                     << describeDefaultAdapter(ids, reader) << "\n";
        }
    }
    SUCCEED();
}

TEST(test_pcscreaderunit, create_chip_desfire_with_sam)
{
    ReportSection section("desfire_sam");
    const char *const samTypes[]     = {"SAM_AV1", "SAM_AV2", "SAM_AV3"};
    const char *const desfireTypes[] = {"DESFire", "DESFireEV1", "DESFireEV2", "DESFireEV3", "DUOX"};
    for (const auto &factory : readerFactories())
    {
        for (const char *samType : samTypes)
        {
            for (const char *desfireType : desfireTypes)
            {
                Ids ids;
                auto samReader = factory.create();
                auto sam       = std::dynamic_pointer_cast<SAMChip>(samReader->createChip(samType));
                auto reader    = factory.create();
                ids(reader, "reader");
                std::string before = sam ? describeChip(ids, samReader, sam) : "sam=null";
                Peek::call_setSAMChip(*reader, sam);
                std::string chip = guarded([&]() { return describeChip(ids, reader, reader->createChip(desfireType)); });
                std::string after = sam ? describeChip(ids, samReader, sam) : "sam=null";
                report() << factory.label << " sam='" << samType << "' x '" << desfireType << "':\n    sam before: "
                         << before << "\n    chip: " << chip << "\n    sam after: " << after << "\n";
            }
        }
    }
    SUCCEED();
}

TEST(test_pcscreaderunit, proxy_delegation)
{
    ReportSection section("proxy");
    const char *const names[] = {"OMNIKEY CardMan 5x21-CL 0", "OMNIKEY CardMan 5x21 LAN 0", "OMNIKEY 5022 0",
                                 "OMNIKEY CardMan 5x25 0", "SCL01x Contactless 0", "Cherry test 0",
                                 "SpringCard test 0", "ACS ACR122 0", "ACS ACR1222 3S PICC Reader PICC 0",
                                 "id3 Semiconductors test 0", "Unknown test reader 0"};
    for (const char *name : names)
    {
        Ids ids;
        // A reader unit always has its provider in real use (serialize() needs it).
        auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
        ids(provider, "provider");
        auto outer = std::make_shared<PCSCReaderUnit>("");
        ids(outer, "reader");
        outer->setReaderProvider(provider);
        report() << "=== " << name << "\n";
        report() << "[new]\n" << describeReaderAndProxy(ids, outer);

        report() << "[setName] " << guarded([&]() { outer->setName(name); return std::string("ok"); }) << "\n";
        report() << describeReaderAndProxy(ids, outer);

        auto config = std::make_shared<PCSCReaderUnitConfiguration>();
        ids(config, "config");
        outer->setConfiguration(config);
        report() << "[setConfiguration]\n" << describeReaderAndProxy(ids, outer);

        report() << "[setCardTechnologies] "
                 << guarded([&]() { outer->setCardTechnologies(0x5); return std::string("ok"); }) << "\n" << describeReaderAndProxy(ids, outer);

        auto acs = std::make_shared<ACSACR1222LReaderUnit>("ACS ACR1222 3S PICC Reader PICC 9");
        outer->setLCDDisplay(acs->getLCDDisplay());
        outer->setLEDBuzzerDisplay(acs->getLEDBuzzerDisplay());
        report() << "[setLCD/LED]\n" << describeReaderAndProxy(ids, outer);

        auto samSource = std::make_shared<PCSCReaderUnit>("SAM source");
        auto sam       = std::dynamic_pointer_cast<SAMChip>(samSource->createChip("SAM_AV2"));
        Peek::call_setSAMChip(*outer, sam);
        Peek::call_setSAMReaderUnit(*outer, samSource);
        report() << "[setSAM]\n" << describeReaderAndProxy(ids, outer);

        report() << "[createChip DESFireEV2] "
                 << guarded([&]() { return describeChip(ids, outer, outer->createChip("DESFireEV2")); }) << "\n";
        report() << "[createChip Mifare1K] "
                 << guarded([&]() { return describeChip(ids, outer, outer->createChip("Mifare1K")); }) << "\n";

        auto chip = outer->createChip("DESFire");
        Peek::call_setSingleChip(*outer, chip);
        report() << "[setSingleChip]\n" << describeReaderAndProxy(ids, outer);

        report() << "[getService] " << guarded([&]() { return typeName(outer->getService(RST_LICENSE_CHECKER)); }) << "\n";
        report() << "[beginTransaction] " << guarded([&]() { outer->beginTransaction(); return std::string("ok"); }) << "\n";
        report() << "[endTransaction] " << guarded([&]() { outer->endTransaction(SCARD_LEAVE_CARD); return std::string("ok"); }) << "\n";
        report() << "[getReaderSerialNumber] '" << guarded([&]() { return outer->getReaderSerialNumber(); }) << "'\n";
        report() << "[getT_CL_ISOType] " << guarded([&]() {
            bool a = true, b = true;
            outer->getT_CL_ISOType(a, b);
            return std::to_string(a) + std::to_string(b);
        }) << "\n";
        if (outer->getPCSCType() != PCSC_RUT_OMNIKEY_XX21 && outer->getPCSCType() != PCSC_RUT_OMNIKEY_LAN_XX21 &&
            outer->getPCSCType() != PCSC_RUT_OMNIKEY_XX22)
        {
            report() << "[changeReaderKey] "
                     << guarded([&]() { outer->changeReaderKey(nullptr, ByteVector()); return std::string("ok"); }) << "\n";
        }

        report() << "[disconnect] " << guarded([&]() { outer->disconnect(); return std::string("ok"); }) << "\n";
        report() << describeReaderAndProxy(ids, outer);

        std::string xml = guarded([&]() { return serialized(outer); });
        report() << "[serialize]\n" << xml << "\n";

        boost::property_tree::ptree tree;
        std::string read = guarded([&]() {
            std::istringstream in(xml);
            boost::property_tree::read_xml(in, tree);
            return std::string("ok");
        });
        if (read != "ok")
            continue;
        auto restored = std::make_shared<PCSCReaderUnit>("");
        ids(restored, "reader");
        restored->setReaderProvider(provider);
        report() << "[unSerialize] " << guarded([&]() {
            restored->unSerialize(tree.get_child(restored->getDefaultXmlNodeName()));
            return std::string("ok");
        }) << "\n";
        report() << describeReaderAndProxy(ids, restored);
        report() << "[re-serialize]\n" << guarded([&]() { return serialized(restored); }) << "\n";
    }
    SUCCEED();
}

// Disabled by default: needs a connected PC/SC reader. Run with --gtest_also_run_disabled_tests.
TEST(test_pcscreaderunit, DISABLED_hardware)
{
    ReportSection section("hardware");
    auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
    ASSERT_TRUE(provider);

    for (const auto &listed : provider->getReaderList())
    {
        Ids ids;
        auto unit = std::dynamic_pointer_cast<PCSCReaderUnit>(listed);
        ASSERT_TRUE(unit);
        ids(unit, "reader");
        report() << "=== reader '" << unit->getName() << "' class=" << typeName(unit) << "\n";
        report() << "[connectToReader] " << guarded([&]() { return std::to_string(unit->connectToReader()); }) << "\n";
        report() << "[waitInsertion] " << guarded([&]() { return std::to_string(unit->waitInsertion(3000)); }) << "\n"
                 << describeReaderAndProxy(ids, unit);
        if (unit->getSingleChip())
        {
            report() << "[connect] " << guarded([&]() { return std::to_string(unit->connect()); }) << "\n";
            report() << "[chip] " << describeChip(ids, unit, unit->getSingleChip()) << "\n";
            report() << "[chip identifier] " << BufferHelper::getHex(unit->getSingleChip()->getChipIdentifier()) << "\n";
            report() << "[getCardSerialNumber] "
                     << guarded([&]() { return BufferHelper::getHex(unit->getCardSerialNumber()); }) << "\n";
            report() << "[getReaderSerialNumber] '" << guarded([&]() { return unit->getReaderSerialNumber(); }) << "'\n";
            report() << describeReaderAndProxy(ids, unit);
            report() << "[disconnect] " << guarded([&]() { unit->disconnect(); return std::string("ok"); }) << "\n";
            report() << "[waitRemoval] " << guarded([&]() { return std::to_string(unit->waitRemoval(200)); }) << "\n";
        }
        report() << "[disconnectFromReader] "
                 << guarded([&]() { unit->disconnectFromReader(); return std::string("ok"); }) << "\n"
                 << describeReaderAndProxy(ids, unit);
    }
    SUCCEED();
}

// Disabled by default: needs connected PC/SC readers (no card needed). Run with --gtest_also_run_disabled_tests.
TEST(test_pcscreaderunit, DISABLED_reader_name_matching)
{
    ReportSection section("reader_names");

    auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
    ASSERT_TRUE(provider);

    std::vector<std::string> names;
    for (const auto &listed : provider->getReaderList())
    {
        names.push_back(listed->getName());
        report() << "connected reader: '" << listed->getName() << "'\n";
    }
    ASSERT_FALSE(names.empty());

    std::vector<std::string> requests = {names.front(), names.back(), ".*", "HID Global.*", ".*CL.*", ".*5422 .*",
                                         "[", "(unclosed", "No such reader", "", ".*Reader 0"};
    for (const auto &request : requests)
    {
        Ids ids;
        auto unit = std::make_shared<PCSCReaderUnit>(request);
        unit->setReaderProvider(provider);
        std::string inserted = guarded([&]() { return std::to_string(unit->waitInsertion(1)); });
        report() << "request '" << request << "': waitInsertion=" << inserted << " name after='" << unit->getName()
                 << "' connectedName='" << guarded([&]() { return unit->getConnectedName(); })
                 << "' proxy=" << typeName(Peek::proxy(*unit)) << "\n";
    }
}

// Disabled by default: needs a Nedap Mobile Access card on a connected PC/SC reader. The card type is forced
// as applications do (its ATR alone is not recognized as Nedap). Run with --gtest_also_run_disabled_tests.
TEST(test_pcscreaderunit, DISABLED_hardware_forced_nedap)
{
    ReportSection section("forced_nedap");

    auto provider = LibraryManager::getInstance()->getReaderProvider("PCSC");
    ASSERT_TRUE(provider);

    for (const auto &listed : provider->getReaderList())
    {
        Ids ids;
        auto unit = std::dynamic_pointer_cast<PCSCReaderUnit>(listed);
        ASSERT_TRUE(unit);
        ids(unit, "reader");
        unit->setCardType("NedapMobileAccess");
        report() << "=== reader '" << unit->getName() << "' forced card type=" << unit->getCardType() << "\n";
        report() << "[connectToReader] " << guarded([&]() { return std::to_string(unit->connectToReader()); }) << "\n";
        report() << "[waitInsertion] " << guarded([&]() { return std::to_string(unit->waitInsertion(3000)); }) << "\n";
        if (unit->getSingleChip())
        {
            report() << "[connect] " << guarded([&]() { return std::to_string(unit->connect()); }) << "\n";
            report() << "[chip] " << describeChip(ids, unit, unit->getSingleChip()) << "\n";
            report() << "[chip identifier] " << BufferHelper::getHex(unit->getSingleChip()->getChipIdentifier()) << "\n";
            report() << describeReaderAndProxy(ids, unit);
            report() << "[disconnect] " << guarded([&]() { unit->disconnect(); return std::string("ok"); }) << "\n";
        }
        report() << "[disconnectFromReader] "
                 << guarded([&]() { unit->disconnectFromReader(); return std::string("ok"); }) << "\n";
    }
}
