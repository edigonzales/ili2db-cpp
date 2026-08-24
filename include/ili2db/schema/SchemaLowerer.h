#pragma once

// SchemaLowerer — lowers the backend-independent RelationalModel into the
// physical schema IR (05-database-backends.md §3,
// 08-class-and-api-specification.md §D.31).
//
// The lowerer has no database connection and produces no SQL; dialect
// rendering is a separate step. It does add the T_ILI2DB_* metadata tables
// required to persist the MetadataPlan (05-database-backends.md §3).

#include "ili2db/mapping/RelationalModel.h"
#include "ili2db/schema/Schema.h"

namespace ili2db {
namespace schema {

class SchemaLowerer final {
public:
    /// Backend policy affects physical choices (e.g. UUID storage, serial
    /// columns). No connection object is involved.
    explicit SchemaLowerer(Backend backend) : backend_(backend) {}

    Schema lower(const mapping::RelationalModel& model) const;

    Backend backend() const noexcept { return backend_; }

private:
    Table lowerTable(const mapping::TableMapping& table,
                     const mapping::RelationalModel& model) const;
    DataType lowerDataType(const mapping::ColumnMapping& column) const;

    Backend backend_;
};

/// Definitions of the T_ILI2DB_* metadata tables for the supported
/// compatibility set (09-feature-matrix.md). Shared between SchemaLowerer
/// and the metadata module so that the definitions exist exactly once.
std::vector<Table> metadataTableDefinitions();

} // namespace schema
} // namespace ili2db
