#include "ili2db/transfer/EventImporter.h"

#include "ili2db/transfer/ImportSession.h"

#include <type_traits>
#include <variant>

namespace ili2db {
namespace transfer {

void EventImporter::accept(const iox::IoxEvent& event) {
    std::visit(
        [&](const auto& concrete) {
            using T = std::decay_t<decltype(concrete)>;
            if constexpr (std::is_same_v<T, iox::StartTransferEvent>) {
                session_.startTransfer(concrete);
            } else if constexpr (std::is_same_v<T, iox::StartBasketEvent>) {
                session_.startBasket(concrete);
            } else if constexpr (std::is_same_v<T, iox::ObjectEvent>) {
                session_.importObject(concrete);
            } else if constexpr (std::is_same_v<T, iox::EndBasketEvent>) {
                session_.endBasket(concrete);
            } else if constexpr (std::is_same_v<T, iox::EndTransferEvent>) {
                session_.finishTransfer(concrete);
            }
        },
        event);
}

} // namespace transfer
} // namespace ili2db
