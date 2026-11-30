#include "AirportQCAEthernetInterface.hpp"
#include "AirportQCA.hpp"
#include <net/if.h>
#include <net/if_var.h>

extern "C" bool qcaIONetworkSetInterfaceSubType(IONetworkInterface *iface, UInt32 subType)
    __asm__("__ZN18IONetworkInterface19setInterfaceSubTypeEj");

#define super IOEthernetInterface
OSDefineMetaClassAndStructors(AirportQCAEthernetInterface, IOEthernetInterface)

bool AirportQCAEthernetInterface::initWithSkywalkInterface(IOEthernetController *controller, IO80211SkywalkInterface *interface)
{
    if (!super::init(controller)) return false;
    fSkywalkInterface = interface;
    fAttachedToSkywalk = false;
    return true;
}

IOReturn AirportQCAEthernetInterface::attachToDataLinkLayer(IOOptionBits options, void *parameter)
{
    if (!qcaIONetworkSetInterfaceSubType(this, 3)) {
        return kIOReturnNotReady;
    }

    IOReturn result = super::attachToDataLinkLayer(options, parameter);
    if (result != kIOReturnSuccess) {
        return result;
    }
    if (!fSkywalkInterface || !getIfnet()) {
        return kIOReturnNotReady;
    }

    AirportQCA *driver = OSDynamicCast(AirportQCA, getController());
    if (!driver) {
        return kIOReturnNotReady;
    }

    ifnet_t ifp = getIfnet();

    UInt8 builtIn = 0;
    OSData *builtInData = OSData::withBytes(&builtIn, sizeof(builtIn));
    if (builtInData) {
        fSkywalkInterface->setProperty("built-in", builtInData);
        builtInData->release();
    }

    char ifName[IFNAMSIZ];
    snprintf(ifName, sizeof(ifName), "%s%u", ifnet_name(ifp), ifnet_unit(ifp));
    OSString *nameStr = OSString::withCString(ifName);
    if (nameStr) {
        fSkywalkInterface->setProperty("IOInterfaceName", nameStr);
        nameStr->release();
    }

    OSNumber *unitNum = OSNumber::withNumber(ifnet_unit(ifp), 8);
    if (unitNum) {
        fSkywalkInterface->setProperty(kIOInterfaceUnit, unitNum);
        unitNum->release();
    }

    OSString *prefixStr = OSString::withCString(ifnet_name(ifp));
    if (prefixStr) {
        fSkywalkInterface->setProperty(kIOInterfaceNamePrefix, prefixStr);
        prefixStr->release();
    }

    IOEthernetAddress macAddr = {};
    if (driver->getHardwareAddress(&macAddr) == kIOReturnSuccess) {
        setProperty(kIOMACAddress, (void *)&macAddr, kIOEthernetAddressSize);
    }

    result = driver->prepareSkywalkBSDInterface(ifp);
    if (result != kIOReturnSuccess) {
        fAttachedToSkywalk = false;
        super::detachFromDataLinkLayer(options, parameter);
        return result;
    }

    fAttachedToSkywalk = true;
    fSkywalkInterface->registerService();
    return kIOReturnSuccess;
}

bool AirportQCAEthernetInterface::setLinkState(IO80211LinkState state)
{
    if (!getIfnet()) return false;
    const unsigned int flags = state == kIO80211NetworkLinkUp ? (IFF_UP | IFF_RUNNING) : 0;
    ifnet_set_flags(getIfnet(), flags, IFF_UP | IFF_RUNNING);
    return true;
}

void AirportQCAEthernetInterface::detachFromDataLinkLayer(IOOptionBits options, void *parameter)
{
    fAttachedToSkywalk = false;
    super::detachFromDataLinkLayer(options, parameter);
}

IOService *AirportQCAEthernetInterface::getProvider() const
{
    return fAttachedToSkywalk && fSkywalkInterface ? fSkywalkInterface : super::getProvider();
}
