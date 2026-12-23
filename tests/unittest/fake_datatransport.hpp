#ifndef LOGICALACCESS_TESTS_FAKE_DATATRANSPORT_HPP
#define LOGICALACCESS_TESTS_FAKE_DATATRANSPORT_HPP

#include <logicalaccess/readerproviders/datatransport.hpp>

#include <functional>
#include <vector>

/// Transport without hardware: a function plays the role of the device. An empty answer
/// stands for a device which does not answer.
class FakeDataTransport : public logicalaccess::DataTransport
{
  public:
    using Device = std::function<ByteVector(const ByteVector &)>;

    explicit FakeDataTransport(Device device)
        : device_(std::move(device))
    {
    }

    std::string getTransportType() const override { return "Fake"; }
    bool connect() override { return true; }
    void disconnect() override { ++disconnections; }
    bool isConnected() override { return true; }
    std::string getName() const override { return "Fake"; }
    void serialize(boost::property_tree::ptree &) override {}
    void unSerialize(boost::property_tree::ptree &) override {}
    std::string getDefaultXmlNodeName() const override { return "FakeDataTransport"; }

    std::vector<ByteVector> sent;
    std::vector<long> timeouts;
    int disconnections = 0;

  protected:
    void send(const ByteVector &data) override
    {
        sent.push_back(data);
        answer_ = device_(data);
    }

    ByteVector receive(long timeout) override
    {
        timeouts.push_back(timeout);
        return std::move(answer_);
    }

  private:
    Device device_;
    ByteVector answer_;
};

#endif
