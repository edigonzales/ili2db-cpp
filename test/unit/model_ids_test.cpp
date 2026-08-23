// Unit test: stable ID types (08-class-and-api-specification.md §B.4).
// IDs are FQN strings: equality/ordering follow the value, std::hash is
// provided, and values are preserved verbatim (serialization contract).

#include "ili2db/model/Ids.h"

#include "../support/TestFramework.h"

#include <set>
#include <string>
#include <unordered_set>
#include <utility>

using ili2db::model::ClassId;
using ili2db::model::DomainId;
using ili2db::model::ModelId;
using ili2db::model::PropertyId;
using ili2db::model::TopicId;

int main() {
    ili2db::test::TestContext context;

    // Construction and value preservation
    const ModelId model("DemoModel");
    TEST_CHECK_EQ(context, model.value, std::string("DemoModel"));

    const TopicId topic("DemoModel.Objects");
    const ClassId klass("DemoModel.Objects.Thing");
    const PropertyId property("DemoModel.Objects.Thing.attr");
    const DomainId domain("DemoModel.Color");

    // Equality and ordering follow the value
    TEST_CHECK(context, ClassId("A.B") == ClassId("A.B"));
    TEST_CHECK(context, ClassId("A.B") != ClassId("A.C"));
    TEST_CHECK(context, ClassId("A.B") < ClassId("A.C"));
    TEST_CHECK(context, PropertyId("X.a") < PropertyId("X.b"));

    // Ordering across different ID types is irrelevant, but within a type
    // a sorted set must be deterministic.
    const std::set<ClassId> sorted{ClassId("M.T.C"),
                                   ClassId("M.T.A"),
                                   ClassId("M.T.B")};
    TEST_CHECK(context, sorted.begin()->value == "M.T.A");

    // Hashable: usable as unordered_set/unordered_map keys.
    std::unordered_set<ClassId> set;
    set.insert(klass);
    set.insert(ClassId("DemoModel.Objects.Thing"));  // same value
    TEST_CHECK(context, set.size() == 1);
    TEST_CHECK(context, set.count(ClassId("DemoModel.Objects.Thing")) == 1);
    TEST_CHECK(context, set.count(ClassId("Other.Class")) == 0);

    // Cross-type independence: same string value, different ID types
    // (cross-type comparison is intentionally not provided).
    TEST_CHECK(context, ModelId("X").value == TopicId("X").value);

    // Default-constructed IDs are empty.
    const ClassId empty;
    TEST_CHECK(context, empty.value.empty());

    return ili2db::test::exitCode(context);
}
