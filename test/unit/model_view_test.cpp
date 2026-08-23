// Unit test: ModelView semantics (06-implementation-phases.md phase 1).
//
// Covers: IDs/FQNs, ClassInfo, PropertyInfo, resolved types, multiplicity,
// inheritance chains, transfer property order, transient exclusion,
// reference target expansion, role strongness, OID info, crs(), lookup
// errors and determinism. The full corpus is exercised separately by
// model_corpus_test.

#include "ili2db/core/Error.h"
#include "ili2db/model/ModelInspection.h"
#include "ili2db/model/ModelView.h"

#include "../support/ModelTestUtil.h"
#include "../support/TestFramework.h"

#include <optional>
#include <string>
#include <variant>
#include <vector>

using namespace ili2db::model;

namespace {

const std::string kBasicsModel = ili2db::test::modelHead("BasicsModel", "2.3") +
                                 R"(
  DOMAIN
    Color = (red, green, blue);

  TOPIC Objects =
    STRUCTURE Tag =
      label : TEXT*20;
    END Tag;

    CLASS Thing =
      id : MANDATORY TEXT*10;
      name : TEXT*40;
      color : Color;
      tags : LIST {0..*} OF Tag;
      note (TRANSIENT) : TEXT*10 := name;
    END Thing;
  END Objects;
END BasicsModel.
)";

const std::string kHierarchyModel =
    ili2db::test::modelHead("HierarchyModel", "2.3") +
    R"(
  TOPIC Objects =
    CLASS Base (ABSTRACT) =
      baseAttr : TEXT*20;
    END Base;

    CLASS Middle EXTENDS Base =
      middleAttr : TEXT*20;
    END Middle;

    CLASS Leaf EXTENDS Middle =
      leafAttr : TEXT*20;
    END Leaf;
  END Objects;
END HierarchyModel.
)";

const std::string kReferenceModel =
    ili2db::test::modelHead("RefTargetsModel", "2.4") +
    R"(
  TOPIC Objects =
    CLASS Node (ABSTRACT) =
      name : TEXT*20;
    END Node;

    CLASS Alpha EXTENDS Node =
    END Alpha;

    CLASS Beta EXTENDS Node =
    END Beta;

    CLASS Gamma EXTENDS Beta =
    END Gamma;

    CLASS Holder =
      refToNode : REFERENCE TO Node;
      refToBeta : REFERENCE TO Beta;
    END Holder;
  END Objects;
END RefTargetsModel.
)";

const std::string kRoleModel =
    ili2db::test::modelHead("RoleModel", "2.3") +
    R"(
  TOPIC Objects =
    CLASS Group =
      name : MANDATORY TEXT*20;
    END Group;

    CLASS Member =
      memberName : TEXT*20;
    END Member;

    ASSOCIATION GroupMembers =
      group -<> {0..1} Group;
      members -- {0..*} Member;
    END GroupMembers;

    ASSOCIATION Ownership =
      owner -- {0..1} Group;
      owned -<#> {0..1} Member;
    END Ownership;
  END Objects;
END RoleModel.
)";

const std::string kOidModel = ili2db::test::modelHead("OidTestModel", "2.3") +
                              R"(
  TOPIC UuidTopic =
    OID AS INTERLIS.UUIDOID;
    CLASS WithUuid =
      name : TEXT*20;
    END WithUuid;
  END UuidTopic;

  TOPIC PlainTopic =
    CLASS WithoutOid =
      name : TEXT*20;
    END WithoutOid;
  END PlainTopic;
END OidTestModel.
)";

const std::string kGeometryModel =
    ili2db::test::modelHead("GeomModel", "2.3") +
    R"(
  DOMAIN
    Coord2 = COORD 2460000.000 .. 2870000.000 [m], 1045000.000 .. 1310000.000 [m];

  TOPIC Objects =
    CLASS Geo =
      point : Coord2;
      arcLine : POLYLINE WITH (STRAIGHTS, ARCS) VERTEX Coord2;
    END Geo;
  END Objects;
END GeomModel.
)";

const ScalarTypeInfo& scalar(const ResolvedType& type) {
    return std::get<ScalarTypeInfo>(type.value);
}

const GeometryInfo& geometry(const ResolvedType& type) {
    return std::get<GeometryInfo>(type.value);
}

const ReferenceInfo& reference(const ResolvedType& type) {
    return std::get<ReferenceInfo>(type.value);
}

} // namespace

int main() {
    ili2db::test::TestContext context;

    // -- lookup errors carry context --------------------------------------
    {
        ili2db::test::CompiledModel compiled("BasicsModel.ili", kBasicsModel);
        TEST_CHECK(context, compiled.success());
        if (!compiled.success()) {
            return ili2db::test::exitCode(context);
        }
        const ModelView& view = compiled.modelView();
        bool threw = false;
        try {
            (void)view.classInfo(ClassId("No.Such.Class"));
        } catch (const ili2db::Ili2dbError& error) {
            threw = true;
            TEST_CHECK(context,
                       error.code() == ili2db::ErrorCode::InvalidArgument);
            TEST_CHECK(context,
                       error.context().classFqn &&
                           *error.context().classFqn == "No.Such.Class");
        }
        TEST_CHECK(context, threw);
    }

    // -- scalar basics: types, multiplicity, transient --------------------
    {
        ili2db::test::CompiledModel compiled("BasicsModel.ili", kBasicsModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        TEST_CHECK_EQ(context, view.models().size(), 2u);  // + INTERLIS
        TEST_CHECK(context, view.models()[0].value == "BasicsModel");

        const auto topic = view.topics(ModelId("BasicsModel"));
        TEST_CHECK_EQ(context, topic.size(), 1u);
        TEST_CHECK_EQ(context, topic[0].value,
                      std::string("BasicsModel.Objects"));

        // classes() returns all class-like elements (classes, structures,
        // associations) of every model (including the implicit INTERLIS base
        // model); consumers filter by ClassInfo.model.
        const auto classes = view.classes();
        std::size_t basicsClassCount = 0;
        for (const ClassId& id : classes) {
            if (view.classInfo(id).model.value == "BasicsModel") {
                ++basicsClassCount;
            }
        }
        TEST_CHECK_EQ(context, basicsClassCount, 2u);

        const auto thing = view.findClass("BasicsModel.Objects.Thing");
        TEST_CHECK(context, thing.has_value());
        const ClassId thingId = *thing;
        const ClassInfo info = view.classInfo(thingId);
        TEST_CHECK(context, info.kind == ClassKind::Class);
        TEST_CHECK(context, !info.abstract);
        TEST_CHECK_EQ(context, info.model.value, std::string("BasicsModel"));
        TEST_CHECK(context,
                   info.topic &&
                       info.topic->value == "BasicsModel.Objects");
        TEST_CHECK(context, !info.baseClass.has_value());
        TEST_CHECK(context, info.directSubclasses.empty());

        // declared properties include the transient one
        const auto declared = view.declaredProperties(thingId);
        TEST_CHECK_EQ(context, declared.size(), 5u);

        // transfer properties exclude transient
        const auto transfer = view.transferProperties(thingId);
        TEST_CHECK_EQ(context, transfer.size(), 4u);
        TEST_CHECK_EQ(context, transfer[0].value,
                      std::string("BasicsModel.Objects.Thing.id"));

        const auto id = view.findProperty(thingId, "id");
        TEST_CHECK(context, id.has_value());
        const PropertyInfo idInfo = view.propertyInfo(*id);
        TEST_CHECK(context, idInfo.mandatory);
        TEST_CHECK(context, idInfo.multiplicity.min == 1);
        TEST_CHECK(context, idInfo.multiplicity.max &&
                               *idInfo.multiplicity.max == 1);
        TEST_CHECK(context,
                   scalar(idInfo.type).kind == ScalarKind::Text);
        TEST_CHECK(context,
                   scalar(idInfo.type).maxLength &&
                       *scalar(idInfo.type).maxLength == 10u);

        const auto name = view.findProperty(thingId, "name");
        TEST_CHECK(context, name.has_value());
        const PropertyInfo nameInfo = view.propertyInfo(*name);
        TEST_CHECK(context, !nameInfo.mandatory);
        TEST_CHECK(context, nameInfo.multiplicity.min == 0);
        TEST_CHECK(context, nameInfo.multiplicity.isOptional());
        TEST_CHECK(context, nameInfo.multiplicity.isSingleValued());
        TEST_CHECK(context,
                   scalar(nameInfo.type).maxLength &&
                       *scalar(nameInfo.type).maxLength == 40u);

        const auto tags = view.findProperty(thingId, "tags");
        TEST_CHECK(context, tags.has_value());
        const PropertyInfo tagsInfo = view.propertyInfo(*tags);
        const auto* collection =
            std::get_if<CollectionTypeInfo>(&tagsInfo.type.value);
        TEST_CHECK(context, collection != nullptr);
        if (collection != nullptr) {
            TEST_CHECK(context, collection->ordered);
            TEST_CHECK(context, collection->multiplicity.isUnbounded());
            const auto* element =
                std::get_if<StructureTypeInfo>(&collection->elementType->value);
            TEST_CHECK(context, element != nullptr);
            if (element != nullptr) {
                TEST_CHECK_EQ(context, element->structureClass.value,
                              std::string("BasicsModel.Objects.Tag"));
            }
        }

        const auto color = view.findProperty(thingId, "color");
        TEST_CHECK(context, color.has_value());
        const PropertyInfo colorInfo = view.propertyInfo(*color);
        TEST_CHECK(context,
                   scalar(colorInfo.type).kind == ScalarKind::Enumeration);

        const auto note = view.findProperty(thingId, "note");
        TEST_CHECK(context, note.has_value());
        TEST_CHECK(context, view.propertyInfo(*note).transient);

        // transient property has no transfer mapping
        bool transientInTransfer = false;
        for (const PropertyId& propertyId : transfer) {
            if (propertyId.value == "BasicsModel.Objects.Thing.note") {
                transientInTransfer = true;
            }
        }
        TEST_CHECK(context, !transientInTransfer);

        // stable ids: class lookups
        TEST_CHECK(context,
                   view.findClass("BasicsModel.Objects.Thing") ==
                       thingId);
        TEST_CHECK(context, !view.findClass("BasicsModel.Objects.Nope")
                                .has_value());
    }

    // -- inheritance chains and transfer order ----------------------------
    {
        ili2db::test::CompiledModel compiled("HierarchyModel.ili",
                                             kHierarchyModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        const ClassId leaf("HierarchyModel.Objects.Leaf");
        const auto chain = view.inheritanceChain(leaf);
        TEST_CHECK_EQ(context, chain.size(), 3u);
        TEST_CHECK_EQ(context, chain[0].value,
                      std::string("HierarchyModel.Objects.Base"));
        TEST_CHECK_EQ(context, chain[1].value,
                      std::string("HierarchyModel.Objects.Middle"));
        TEST_CHECK_EQ(context, chain[2].value, leaf.value);

        TEST_CHECK(context,
                   view.isSubclassOf(leaf,
                                     ClassId("HierarchyModel.Objects.Base")));
        TEST_CHECK(context, !view.isSubclassOf(
                                ClassId("HierarchyModel.Objects.Base"), leaf));

        const ClassInfo baseInfo =
            view.classInfo(ClassId("HierarchyModel.Objects.Base"));
        TEST_CHECK(context, baseInfo.abstract);
        TEST_CHECK(context, baseInfo.directSubclasses.size() == 1);
        TEST_CHECK(context,
                   baseInfo.directSubclasses[0].value ==
                       "HierarchyModel.Objects.Middle");

        const ClassInfo middleInfo =
            view.classInfo(ClassId("HierarchyModel.Objects.Middle"));
        TEST_CHECK(context,
                   middleInfo.baseClass &&
                       middleInfo.baseClass->value ==
                           "HierarchyModel.Objects.Base");

        // transfer order: root to leaf, baseAttr first
        const auto transfer = view.transferProperties(leaf);
        TEST_CHECK_EQ(context, transfer.size(), 3u);
        TEST_CHECK_EQ(context, transfer[0].value,
                      std::string("HierarchyModel.Objects.Base.baseAttr"));
        TEST_CHECK_EQ(context, transfer[2].value,
                      std::string("HierarchyModel.Objects.Leaf.leafAttr"));

        // abstract base is not transferable; concrete leaves are
        const auto transferable = view.transferableClasses();
        bool hasBase = false;
        bool hasLeaf = false;
        for (const ClassId& id : transferable) {
            hasBase = hasBase || id.value == "HierarchyModel.Objects.Base";
            hasLeaf = hasLeaf || id.value == "HierarchyModel.Objects.Leaf";
        }
        TEST_CHECK(context, !hasBase);
        TEST_CHECK(context, hasLeaf);
    }

    // -- reference targets: abstract bases expand to concrete classes -----
    {
        ili2db::test::CompiledModel compiled("RefTargetsModel.ili",
                                             kReferenceModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        const auto refToNode =
            view.findProperty(ClassId("RefTargetsModel.Objects.Holder"),
                              "refToNode");
        TEST_CHECK(context, refToNode.has_value());
        const auto targets = view.concreteReferenceTargets(*refToNode);
        TEST_CHECK_EQ(context, targets.size(), 3u);
        TEST_CHECK_EQ(context, targets[0].value,
                      std::string("RefTargetsModel.Objects.Alpha"));
        TEST_CHECK_EQ(context, targets[1].value,
                      std::string("RefTargetsModel.Objects.Beta"));
        TEST_CHECK_EQ(context, targets[2].value,
                      std::string("RefTargetsModel.Objects.Gamma"));

        const auto refToBeta =
            view.findProperty(ClassId("RefTargetsModel.Objects.Holder"),
                              "refToBeta");
        TEST_CHECK(context, refToBeta.has_value());
        const auto betaTargets = view.concreteReferenceTargets(*refToBeta);
        TEST_CHECK_EQ(context, betaTargets.size(), 2u);
        TEST_CHECK_EQ(context, betaTargets[0].value,
                      std::string("RefTargetsModel.Objects.Beta"));
        TEST_CHECK_EQ(context, betaTargets[1].value,
                      std::string("RefTargetsModel.Objects.Gamma"));

        const PropertyInfo refInfo = view.propertyInfo(*refToNode);
        const ReferenceInfo& referenceType = reference(refInfo.type);
        TEST_CHECK(context, !referenceType.external);
        TEST_CHECK(context, referenceType.targetClasses.size() == 1);
        TEST_CHECK_EQ(context, referenceType.targetClasses[0].value,
                      std::string("RefTargetsModel.Objects.Node"));
    }

    // -- roles: strongness, ordered, multiplicity --------------------------
    {
        ili2db::test::CompiledModel compiled("RoleModel.ili", kRoleModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        const ClassId associationId("RoleModel.Objects.GroupMembers");
        const ClassInfo associationInfo = view.classInfo(associationId);
        TEST_CHECK(context,
                   associationInfo.kind == ClassKind::Association);

        const auto groupRole =
            view.findProperty(associationId, "group");
        TEST_CHECK(context, groupRole.has_value());
        const PropertyInfo groupInfo = view.propertyInfo(*groupRole);
        TEST_CHECK(context, groupInfo.kind == PropertyKind::Role);
        TEST_CHECK(context,
                   reference(groupInfo.type).strongness ==
                       RoleStrongness::Aggregation);
        TEST_CHECK(context, groupInfo.multiplicity.max &&
                               *groupInfo.multiplicity.max == 1);

        const ClassId ownershipId("RoleModel.Objects.Ownership");
        const auto ownedRole = view.findProperty(ownershipId, "owned");
        TEST_CHECK(context, ownedRole.has_value());
        const PropertyInfo ownedInfo = view.propertyInfo(*ownedRole);
        TEST_CHECK(context,
                   reference(ownedInfo.type).strongness ==
                       RoleStrongness::Composition);

        // transferable classes: binary associations without attributes and
        // with a 1-side are lightweight/embedded (aligned with iox-cpp
        // transfer semantics) and therefore not top-level transferable.
        const auto transferable = view.transferableClasses();
        bool hasGroupMembers = false;
        bool hasOwnership = false;
        for (const ClassId& id : transferable) {
            hasGroupMembers =
                hasGroupMembers || id.value == "RoleModel.Objects.GroupMembers";
            hasOwnership =
                hasOwnership || id.value == "RoleModel.Objects.Ownership";
        }
        TEST_CHECK(context, !hasGroupMembers);
        TEST_CHECK(context, !hasOwnership);

        // role owner is the association
        const ClassId groupId("RoleModel.Objects.Group");
        const auto transferOfGroup = view.transferProperties(groupId);
        bool sawMembersRole = false;
        for (const PropertyId& id : transferOfGroup) {
            sawMembersRole =
                sawMembersRole ||
                id.value == "RoleModel.Objects.GroupMembers.members";
        }
        TEST_CHECK(context, sawMembersRole);
    }

    // -- OID info ----------------------------------------------------------
    {
        ili2db::test::CompiledModel compiled("OidTestModel.ili", kOidModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        const OidInfo uuidInfo =
            view.oidInfo(ClassId("OidTestModel.UuidTopic.WithUuid"));
        TEST_CHECK(context, uuidInfo.domain.has_value());
        TEST_CHECK(context, uuidInfo.domain->value == "INTERLIS.UUIDOID");
        TEST_CHECK(context, uuidInfo.uuid);

        const OidInfo plainInfo =
            view.oidInfo(ClassId("OidTestModel.PlainTopic.WithoutOid"));
        TEST_CHECK(context, !plainInfo.domain.has_value());
        TEST_CHECK(context, !plainInfo.uuid);
    }

    // -- geometry info and crs ---------------------------------------------
    {
        ili2db::test::CompiledModel compiled("GeomModel.ili", kGeometryModel);
        TEST_CHECK(context, compiled.success());
        const ModelView& view = compiled.modelView();

        const ClassId geoId("GeomModel.Objects.Geo");
        const auto point = view.findProperty(geoId, "point");
        TEST_CHECK(context, point.has_value());
        const PropertyInfo pointInfo = view.propertyInfo(*point);
        const GeometryInfo& pointGeometry = geometry(pointInfo.type);
        TEST_CHECK(context, pointGeometry.kind == GeometryKind::Coord);
        TEST_CHECK(context, pointGeometry.dimension == 2);
        TEST_CHECK(context, !pointGeometry.hasArcs);

        const auto arcLine = view.findProperty(geoId, "arcLine");
        TEST_CHECK(context, arcLine.has_value());
        const PropertyInfo arcLineInfo = view.propertyInfo(*arcLine);
        const GeometryInfo& lineGeometry = geometry(arcLineInfo.type);
        TEST_CHECK(context, lineGeometry.kind == GeometryKind::Polyline);
        TEST_CHECK(context, lineGeometry.hasArcs);
        TEST_CHECK(context, !lineGeometry.hasCustomLineForms);

        // named coordinate domain is reported; EPSG binding is phase 4
        const auto pointCrs = view.crs(*point);
        TEST_CHECK(context, pointCrs.has_value());
        if (pointCrs.has_value()) {
            TEST_CHECK(context,
                       pointCrs->coordinateDomain &&
                           pointCrs->coordinateDomain->value ==
                               "GeomModel.Coord2");
            TEST_CHECK(context, pointCrs->code == 0);
        }
    }

    // -- determinism: equal input yields byte-identical canonical JSON -----
    {
        ili2db::test::CompiledModel first("GeomModel.ili", kGeometryModel);
        ili2db::test::CompiledModel second("GeomModel.ili", kGeometryModel);
        TEST_CHECK(context, first.success() && second.success());
        const std::string firstJson = toCanonicalJson(
            ModelInspection::build(first.modelView()));
        const std::string secondJson = toCanonicalJson(
            ModelInspection::build(second.modelView()));
        TEST_CHECK(context, firstJson == secondJson);
    }

    return ili2db::test::exitCode(context);
}
