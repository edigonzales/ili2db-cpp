// Unit test: NamingPolicy and NameRegistry
// (07-test-and-compatibility-strategy.md §4, 03-object-relational-mapping.md
// §17): normalization, collision handling, maximum length, determinism
// independent of map iteration order.

#include "ili2db/core/Error.h"
#include "ili2db/mapping/Naming.h"

#include "../support/TestFramework.h"

#include <string>
#include <vector>

using namespace ili2db;
using namespace ili2db::mapping;

namespace {

model::ClassInfo makeClass(const std::string& fqn) {
    model::ClassInfo info;
    info.id = model::ClassId(fqn);
    info.qualifiedName = fqn;
    const std::size_t dot = fqn.find_last_of('.');
    info.name = dot == std::string::npos ? fqn : fqn.substr(dot + 1);
    const std::size_t firstDot = fqn.find('.');
    if (dot != std::string::npos && firstDot != dot) {
        info.model = model::ModelId(fqn.substr(0, firstDot));
        info.topic = model::TopicId(fqn.substr(0, dot));
    }
    return info;
}

PropertyPath makePath(const std::string& propertyFqn) {
    PropertyPath path;
    PropertyPathSegment segment;
    segment.kind = PathSegmentKind::Property;
    segment.property = model::PropertyId(propertyFqn);
    path.segments.push_back(segment);
    return path;
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    NamingOptions options;
    const BackendCapabilities postgres = postgresCapabilities();

    {
        NamingPolicy policy(options, postgres);
        // Lowercasing.
        const model::ClassInfo info =
            makeClass("DemoModel.Objects.MyClass");
        TEST_CHECK_EQ(context, policy.preferredTableName(info),
                      std::string("myclass"));
        // Column names from property paths.
        const PropertyPath path =
            makePath("DemoModel.Objects.MyClass.someAttr");
        TEST_CHECK_EQ(context, policy.preferredColumnName(path),
                      std::string("someattr"));
        // Table name candidates: unqualified, topic-qualified, fully
        // qualified (dots replaced).
        const std::vector<std::string> candidates =
            policy.tableNameCandidates(info);
        TEST_CHECK_EQ(context, candidates.size(), 3u);
        TEST_CHECK_EQ(context, candidates[0], std::string("myclass"));
        TEST_CHECK_EQ(context, candidates[1],
                      std::string("objects_myclass"));
        TEST_CHECK_EQ(context, candidates[2],
                      std::string("demomodel_objects_myclass"));
    }

    // Fully qualified qualification: only the FQN candidate.
    {
        NamingOptions fullyQualified = options;
        fullyQualified.qualification = NameQualification::FullyQualified;
        NamingPolicy policy(fullyQualified, postgres);
        const std::vector<std::string> candidates = policy.tableNameCandidates(
            makeClass("DemoModel.Objects.MyClass"));
        TEST_CHECK_EQ(context, candidates.size(), 1u);
        TEST_CHECK_EQ(context, candidates[0],
                      std::string("demomodel_objects_myclass"));
    }

    // Collision handling: same preferred name gets topic-qualified first,
    // then a deterministic numeric suffix.
    {
        NameRegistry registry(options, postgres);
        const std::string first = registry.allocateTable(
            {"myclass", "objects_myclass", "demo_objects_myclass"},
            "Demo.Objects.MyClass");
        TEST_CHECK_EQ(context, first, std::string("myclass"));
        const std::string second = registry.allocateTable(
            {"myclass", "objects_myclass", "demo_objects_myclass"},
            "Demo.Objects.MyClass2");
        TEST_CHECK_EQ(context, second, std::string("objects_myclass"));
        const std::string third = registry.allocateTable(
            {"myclass", "objects_myclass", "demo_objects_myclass"},
            "Demo.Objects.MyClass3");
        TEST_CHECK_EQ(context, third, std::string("demo_objects_myclass"));
        const std::string fourth = registry.allocateTable(
            {"myclass", "objects_myclass", "demo_objects_myclass"},
            "Demo.Objects.MyClass4");
        TEST_CHECK_EQ(context, fourth, std::string("myclass_1"));
        TEST_CHECK(context, registry.containsTable("myclass"));
        TEST_CHECK(context, registry.containsTable("MYCLASS"));
        TEST_CHECK(context, !registry.containsTable("other"));
    }

    // Case-insensitive collision detection: the registry preserves the
    // caller's casing (the policy decides case), but uniqueness is
    // case-insensitive under lowerCase.
    {
        NameRegistry registry(options, postgres);
        const std::string first =
            registry.allocateTable("sample", "A.Sample");
        const std::string second =
            registry.allocateTable("SAMPLE", "A.Sample2");
        TEST_CHECK_EQ(context, first, std::string("sample"));
        TEST_CHECK(context, second != "sample");
        TEST_CHECK(context,
                   second.find("_1") != std::string::npos);
        TEST_CHECK(context, !registry.containsTable("SAMPLE_9"));
    }

    // Maximum length: names are truncated to the backend limit; truncated
    // collisions get deterministic suffixes within the limit.
    {
        const std::string longName(80, 'a');
        NameRegistry registry(options, postgres);
        const std::string truncated =
            registry.allocateTable(longName, "source");
        TEST_CHECK_EQ(context, truncated.size(), 63u);
        TEST_CHECK(context,
                   truncated == std::string(63, 'a'));

        const std::string longName2(80, 'a');  // same prefix
        const std::string truncated2 =
            registry.allocateTable(longName2, "source2");
        TEST_CHECK_EQ(context, truncated2.size(), 63u);
        TEST_CHECK_EQ(context, truncated2.substr(0, 61),
                      std::string(61, 'a'));
        TEST_CHECK_EQ(context, truncated2.substr(61), std::string("_1"));
    }

    // Columns are a separate namespace per table.
    {
        NameRegistry registry(options, postgres);
        const TableId table("demo");
        const std::string columnA =
            registry.allocateColumn(table, "value", "a");
        const std::string columnB =
            registry.allocateColumn(table, "value", "b");
        TEST_CHECK_EQ(context, columnA, std::string("value"));
        TEST_CHECK_EQ(context, columnB, std::string("value_1"));
        const TableId otherTable("other");
        const std::string columnC =
            registry.allocateColumn(otherTable, "value", "c");
        TEST_CHECK_EQ(context, columnC, std::string("value"));
    }

    // System column names are reserved through the registry: a property
    // named T_Id collides with the reserved system column.
    {
        NameRegistry registry(options, postgres);
        const TableId table("demo");
        const std::string system =
            registry.allocateColumn(table, "T_Id", "system");
        TEST_CHECK_EQ(context, system, std::string("T_Id"));
        const std::string property =
            registry.allocateColumn(table, "t_id", "property");
        TEST_CHECK_EQ(context, property, std::string("t_id_1"));
    }

    // Determinism: repeated allocation sequences produce identical names.
    {
        auto sequence = [&]() {
            NameRegistry registry(options, postgres);
            std::vector<std::string> names;
            names.push_back(registry.allocateTable("alpha", "A.Alpha"));
            names.push_back(registry.allocateTable("beta", "A.Beta"));
            names.push_back(registry.allocateTable("ALPHA", "A.Alpha2"));
            names.push_back(registry.allocateColumn(
                TableId("alpha"), "col", "A.Alpha.col"));
            names.push_back(registry.allocateColumn(
                TableId("alpha"), "COL", "A.Alpha.col2"));
            return names;
        };
        TEST_CHECK(context, sequence() == sequence());
    }

    // A custom identifier limit overrides the backend limit; the policy
    // normalizes case, the registry truncates.
    {
        NamingOptions shortNames = options;
        shortNames.maxIdentifierLength = 10;
        NamingPolicy policy(shortNames, postgres);
        NameRegistry registry(shortNames, postgres);
        const std::string name = registry.allocateTable(
            policy.preferredTableName(
                makeClass("Demo.Objects.AVeryLongTableName")),
            "source");
        TEST_CHECK_EQ(context, name.size(), 10u);
        TEST_CHECK_EQ(context, name, std::string("averylongt"));
    }

    return ili2db::test::exitCode(context);
}
