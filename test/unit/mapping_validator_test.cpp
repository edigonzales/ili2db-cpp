// Unit test: MappingValidator invariants — for every implemented invariant
// at least one negative case (07-test-and-compatibility-strategy.md §4).
//
// Broken models are assembled through detail::RelationalModelBuilder (the
// same construction path the planner uses).

#include "ili2db/core/Error.h"
#include "ili2db/mapping/MappingValidator.h"
#include "ili2db/mapping/detail/RelationalModelBuilder.h"

#include "../support/TestFramework.h"

#include <string>
#include <utility>
#include <variant>

using namespace ili2db;
using namespace ili2db::mapping;

namespace {

TableMapping makeTable(const std::string& id, const std::string& sqlName) {
    TableMapping table;
    table.id = TableId(id);
    table.sqlName = sqlName;
    table.kind = TableKind::Object;
    return table;
}

ColumnMapping makeColumn(const std::string& id, const std::string& sqlName,
                         bool primaryKey = false) {
    ColumnMapping column;
    column.id = ColumnId(id);
    column.sqlName = sqlName;
    column.logicalKind = LogicalColumnKind::String;
    column.primaryKey = primaryKey;
    column.nullable = !primaryKey;
    return column;
}

ClassMapping makeClass(const std::string& classId, const std::string& tableId,
                       const std::vector<std::string>& properties = {}) {
    ClassMapping klass;
    klass.classId = model::ClassId(classId);
    klass.mainTable = TableId(tableId);
    klass.inheritance.classId = model::ClassId(classId);
    klass.inheritance.strategy = ClassStorageStrategy::NewClass;
    klass.inheritance.tableChain.push_back(TableId(tableId));
    for (const std::string& property : properties) {
        klass.properties.emplace_back(property);
    }
    klass.topLevelTransferable = true;
    return klass;
}

ScalarMapping makeScalar(const std::string& id, const std::string& property,
                         const std::string& tableId,
                         const std::string& columnId) {
    ScalarMapping scalar;
    scalar.id = PropertyMappingId(id);
    scalar.property = model::PropertyId(property);
    scalar.table = TableId(tableId);
    scalar.column = ColumnId(columnId);
    scalar.scalarKind = model::ScalarKind::Text;
    PropertyPathSegment segment;
    segment.kind = PathSegmentKind::Property;
    segment.property = model::PropertyId(property);
    scalar.path.segments.push_back(segment);
    return scalar;
}

/// Runs the validator; returns false if it threw MappingInvariantViolation.
bool expectFailure(const RelationalModel& model) {
    MappingValidator validator;
    try {
        validator.validate(model);
        return false;
    } catch (const ili2db::Ili2dbError& error) {
        return error.code() ==
               ili2db::ErrorCode::MappingInvariantViolation;
    }
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    // A fully valid minimal model passes.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(
            makeColumn("demo.T_Id", "T_Id", true));
        table.mappedClass = model::ClassId("Demo.Objects.Sample");
        builder.appendTable(std::move(table));
        builder.appendClass(makeClass("Demo.Objects.Sample", "demo"));
        RelationalModel model = std::move(builder).finish();
        MappingValidator validator;
        validator.validate(model);  // must not throw
        TEST_CHECK(context, true);
    }

    // 1./2. duplicate table id / duplicate table name.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping first = makeTable("demo", "demo");
        first.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        TableMapping second = makeTable("demo", "demo2");
        second.columns.push_back(makeColumn("demo2.T_Id", "T_Id", true));
        builder.appendTable(std::move(first));
        builder.appendTable(std::move(second));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping first = makeTable("demo1", "demo");
        first.columns.push_back(makeColumn("demo1.T_Id", "T_Id", true));
        TableMapping second = makeTable("demo2", "DEMO");
        second.columns.push_back(makeColumn("demo2.T_Id", "T_Id", true));
        builder.appendTable(std::move(first));
        builder.appendTable(std::move(second));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 3. duplicate column name within a table.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        table.columns.push_back(makeColumn("demo.a", "value"));
        table.columns.push_back(makeColumn("demo.b", "value"));
        builder.appendTable(std::move(table));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // missing primary key on an object table.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.a", "value"));
        builder.appendTable(std::move(table));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 6. foreign key to an unknown table / unknown column.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        table.columns.push_back(makeColumn("demo.ref", "ref"));
        ForeignKeyMapping foreignKey;
        foreignKey.stableName = "demo_ref_fk";
        foreignKey.sourceTable = TableId("demo");
        foreignKey.sourceColumns.push_back(ColumnId("demo.ref"));
        foreignKey.targetTable = TableId("missing");
        foreignKey.targetColumns.push_back(ColumnId("missing.T_Id"));
        table.foreignKeys.push_back(std::move(foreignKey));
        builder.appendTable(std::move(table));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 4. duplicate property mapping ids; scalar referencing unknown column.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        table.columns.push_back(makeColumn("demo.value", "value"));
        builder.appendTable(std::move(table));
        builder.appendClass(makeClass("Demo.Objects.Sample", "demo",
                                      {"Demo.Objects.Sample.value"}));
        ScalarMapping scalar =
            makeScalar("Demo.Objects.Sample.value",
                       "Demo.Objects.Sample.value", "demo", "demo.value");
        builder.appendProperty(scalar);
        builder.appendProperty(std::move(scalar));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        builder.appendClass(makeClass("Demo.Objects.Sample", "demo",
                                      {"Demo.Objects.Sample.value"}));
        builder.appendProperty(makeScalar("Demo.Objects.Sample.value",
                                          "Demo.Objects.Sample.value",
                                          "demo", "demo.missing"));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 4b. class mapping referencing an unknown property mapping.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        builder.appendClass(makeClass("Demo.Objects.Sample", "demo",
                                      {"Demo.Objects.Sample.unknown"}));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 8. class mapping without base but multi-table chain.
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        ClassMapping klass = makeClass("Demo.Objects.Sample", "demo");
        klass.inheritance.tableChain.push_back(TableId("other"));
        builder.appendClass(std::move(klass));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 10. ordered collection without sequence column (forward-compatible
    // check for phase 3).
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        CollectionMapping collection;
        collection.id = PropertyMappingId("Demo.Objects.Sample.tags");
        collection.property =
            model::PropertyId("Demo.Objects.Sample.tags");
        collection.table = TableId("demo");
        collection.rowIdColumn = ColumnId("demo.T_Id");
        collection.parentIdColumn = ColumnId("demo.T_Id");
        collection.valueColumn = ColumnId("demo.T_Id");
        collection.ordered = true;  // no sequence column -> violation
        builder.appendProperty(std::move(collection));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 11. structure mapping without parent link (forward-compatible check).
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        StructureMapping structure;
        structure.id =
            PropertyMappingId("Demo.Objects.Sample.address");
        structure.property =
            model::PropertyId("Demo.Objects.Sample.address");
        structure.structureClass =
            model::ClassId("Demo.Objects.Address");
        structure.table = TableId("demo");
        builder.appendProperty(std::move(structure));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 12. internal reference without targets (forward-compatible check).
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        ReferenceMapping reference;
        reference.id = PropertyMappingId("Demo.Objects.Sample.ref");
        reference.property =
            model::PropertyId("Demo.Objects.Sample.ref");
        reference.sourceTable = TableId("demo");
        reference.valueColumn = ColumnId("demo.T_Id");
        reference.storage = ReferenceStorage::InternalSqlId;
        builder.appendProperty(std::move(reference));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    // 13. geometry without CRS decision (forward-compatible check).
    {
        detail::RelationalModelBuilder builder(
            "ili2db-smart2-v1", postgresCapabilities());
        TableMapping table = makeTable("demo", "demo");
        table.columns.push_back(makeColumn("demo.T_Id", "T_Id", true));
        builder.appendTable(std::move(table));
        GeometryMapping geometry;
        geometry.id = PropertyMappingId("Demo.Objects.Sample.geom");
        geometry.property =
            model::PropertyId("Demo.Objects.Sample.geom");
        geometry.table = TableId("demo");
        geometry.column = ColumnId("demo.T_Id");
        geometry.dimension = 2;
        geometry.crs.code = 0;  // no CRS decision
        builder.appendProperty(std::move(geometry));
        TEST_CHECK(context, expectFailure(std::move(builder).finish()));
    }

    return ili2db::test::exitCode(context);
}
