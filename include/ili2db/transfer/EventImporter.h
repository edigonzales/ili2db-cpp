#pragma once

// EventImporter — thin dispatcher from iox events to the ImportSession
// (08 §G.50). The session controls state; this class holds no state of
// its own.

#include "iox/Events.h"

namespace ili2db {
namespace transfer {

class ImportSession;

class EventImporter final {
public:
    explicit EventImporter(ImportSession& session) : session_(session) {}

    void accept(const iox::IoxEvent& event);

private:
    ImportSession& session_;
};

} // namespace transfer
} // namespace ili2db
