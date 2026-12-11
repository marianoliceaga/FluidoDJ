#include "control/HidBridge.h"
#include "control/ControllerPresets.h"

#if FLUIDODJ_HID
 #include <hidapi.h>
#endif

namespace bati
{

struct HidBridge::Device
{
    const ControllerPreset* preset = nullptr;
   #if FLUIDODJ_HID
    hid_device* handle = nullptr;
   #endif
    std::map<int, juce::MemoryBlock> lastReports; // by report ID
    struct LedReport { int id = 0; juce::MemoryBlock bytes; bool dirty = false; }; // report ID not included
    std::vector<LedReport> leds;
};

HidBridge::HidBridge() : juce::Thread ("FluidoDJ HID")
{
   #if FLUIDODJ_HID
    if (hid_init() == 0)
        startThread();
   #endif
}

HidBridge::~HidBridge()
{
    stopThread (2000);

   #if FLUIDODJ_HID
    for (auto& [name, d] : devices)
        if (d->handle != nullptr)
            hid_close (d->handle);
    devices.clear();
    hid_exit();
   #endif
}

void HidBridge::stop()
{
    stopThread (2000);
}

bool HidBridge::isAvailable() const
{
   #if FLUIDODJ_HID
    return true;
   #else
    return false;
   #endif
}

void HidBridge::sendLed (const juce::String& device, int channel, bool isNote, int number, int value)
{
    const juce::ScopedLock sl (lock);
    const auto it = devices.find (device);
    if (it == devices.end())
        return;

    for (auto& r : it->second->leds)
    {
        const auto before = r.bytes;
        if (it->second->preset->hid.setLed (r.bytes, r.id, channel, isNote, number, value) && r.bytes != before)
            r.dirty = true;
    }
}

void HidBridge::run()
{
    while (! threadShouldExit())
    {
        if (juce::Time::getMillisecondCounterHiRes() - lastScanMs > 2000.0)
        {
            scan();
            lastScanMs = juce::Time::getMillisecondCounterHiRes();
        }

        readAll();
        writeLeds();
        wait (2);
    }
}

void HidBridge::scan()
{
   #if FLUIDODJ_HID
    auto* list = hid_enumerate (0, 0);

    for (auto* info = list; info != nullptr; info = info->next)
    {
        const auto* preset = ControllerPresets::findForHid (info->vendor_id, info->product_id, info->usage_page,
                                                            info->usage, info->interface_number);
        if (preset == nullptr)
            continue;

        const auto name = ControllerPresets::hidDeviceName (*preset);
        {
            const juce::ScopedLock sl (lock);
            if (devices.count (name) > 0)
                continue;
        }

        auto* handle = hid_open_path (info->path);
        if (handle == nullptr)
            continue; // another interface of the same device may open; tried on the next entry

        hid_set_nonblocking (handle, 1);

        auto d = std::make_unique<Device>();
        d->preset = preset;
        d->handle = handle;
        for (const auto& [id, size] : preset->hid.outReports)
        {
            Device::LedReport r;
            r.id = id;
            r.bytes.setSize ((size_t) size, true);
            d->leds.push_back (std::move (r));
        }

        {
            const juce::ScopedLock sl (lock);
            devices[name] = std::move (d);
        }

        if (onConnected != nullptr)
            onConnected (name);
    }

    hid_free_enumeration (list);
   #endif
}

void HidBridge::readAll()
{
   #if FLUIDODJ_HID
    std::vector<std::pair<juce::String, juce::MidiMessage>> out;
    std::vector<juce::String> lost;

    {
        const juce::ScopedLock sl (lock);

        for (auto& [name, d] : devices)
        {
            unsigned char buffer[1024];

            for (int reads = 0; reads < 32; ++reads)
            {
                const auto n = hid_read (d->handle, buffer, sizeof (buffer));
                if (n < 0)
                {
                    lost.push_back (name);
                    break;
                }
                if (n == 0)
                    break;

                // Devices that number their reports put the report ID first.
                const auto numbered = std::any_of (d->preset->hid.inputs.begin(), d->preset->hid.inputs.end(),
                                                   [] (const HidField& f) { return f.reportId != 0; });
                const auto reportId = numbered ? (int) buffer[0] : 0;
                const juce::MemoryBlock report (buffer + (numbered ? 1 : 0), (size_t) (n - (numbered ? 1 : 0)));

                auto& previous = d->lastReports[reportId];
                for (const auto& message : d->preset->hid.decode (previous, report, reportId))
                    out.emplace_back (name, message);
                previous = report;
            }
        }

        for (const auto& name : lost)
        {
            hid_close (devices[name]->handle);
            devices.erase (name); // found again by the next scan when it comes back
        }
    }

    if (onMessage != nullptr)
        for (const auto& [name, message] : out)
            onMessage (name, message);
   #endif
}

void HidBridge::writeLeds()
{
   #if FLUIDODJ_HID
    const juce::ScopedLock sl (lock);

    for (auto& [name, d] : devices)
    {
        for (auto& r : d->leds)
        {
            if (! r.dirty || r.bytes.isEmpty())
                continue;

            juce::MemoryBlock report;
            const auto id = (juce::uint8) r.id;
            report.append (&id, 1);
            report.append (r.bytes.getData(), r.bytes.getSize());
            hid_write (d->handle, static_cast<const unsigned char*> (report.getData()), report.getSize());
            r.dirty = false;
        }
    }
   #endif
}

} // namespace bati
