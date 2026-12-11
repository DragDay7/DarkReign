#include "save/saveget.h"

#include "core/dk_globals.h"
#include "world/path.h"
#include "save/save.h"
#include "save/saveblk.h"
#include <cstddef>
#include <initializer_list>

namespace dk {

namespace {

void block(int kind, void* record, int type, std::size_t size) {
    Save_Block_(kind, record, type, static_cast<int>(size));
}

void object_block(void* record, int type, std::size_t size) { block(0, record, type, size); }

template<class Visit>
void save_list(void* header, int head_type, int node_type, int payload_type, Visit visit) {
    auto* list = static_cast<GLL*>(header);
    if (!list) return;
    object_block(list, head_type, sizeof(*list));
    for (auto* node = list->head; node; node = node->next) {
        object_block(node, node_type, sizeof(*node));
        if (payload_type) visit(node->data);
    }
}

void save_plain_list(void* header, int head_type, int node_type) {
    save_list(header, head_type, node_type, 0, [](void*) {});
}

void save_payload_list(void* header, int head_type, int node_type, int payload_type, std::size_t size) {
    save_list(header, head_type, node_type, payload_type,
              [=](void* data) { object_block(data, payload_type, size); });
}

void save_boolean(void* header) {
    save_list(header, 0x65, 0x66, 0x58, Save_GetCriteria);
}

void save_waypoints(void* record) {
    for (auto* node = static_cast<WAYPOINT*>(record); node; node = node->next) {
        object_block(node, 0x26, sizeof(*node));
    }
}

void save_production_buildings(void* header) {
    if (!header) return;
    save_list(header, 0x37, 0x38, 7, [](void* value) {
        object_block(value, 7, sizeof(BUILD_ID));
    });
}

void save_building_queue(void* record) {
    auto* queue = static_cast<BuildingUnitQueue*>(record);
    if (!queue) return;
    object_block(queue, 0x35, sizeof(*queue));
    for (auto* node = queue->overflow.head; node; node = node->next) {
        object_block(node, 0x39, sizeof(*node));
        object_block(node->data, 0x3A, sizeof(BuildingQueueEntry));
    }
}

void save_path_nodes(void* head) {
    for (auto* node = static_cast<PathBlock*>(head); node; node = node->next) {
        object_block(node, 0x2B, sizeof(*node));
    }
}

void save_unit_list(void* head) {
    for (auto* node = static_cast<UNIT_LIST_NODE*>(head); node; node = node->next) {
        object_block(node, 0x23, sizeof(*node));
    }
}

} // namespace

void Save_GetPartNodes(void* record) {
    for (auto* node = static_cast<PART*>(record); node; node = node->next)
        object_block(node, 0x14, sizeof(*node));
}

void Save_GetWaypointNodes(void* record) {
    save_waypoints(record);
}

void Save_GetPathNodes(void* record) {
    save_path_nodes(record);
}

void Save_GetUnitListNodes(void* record) {
    save_unit_list(record);
}

void Save_GetAcceleratedProductionBuildingList(void* record) {
    save_production_buildings(record);
}

void Save_GetUnitsQueuedAtBuilding(void* record) {
    save_building_queue(record);
}

void Save_GetBuildingNodes(void* record) {
    for (auto* node = static_cast<BUILDING*>(record); node; node = node->team_next) {
        save_production_buildings(node->assistants);
        save_building_queue(node->waiting_units);
        save_unit_list(node->held_units.head);
        object_block(node, 8, sizeof(*node));
    }
}

void Save_GetBuildingPackage(void* record) {
    auto* package = static_cast<BuildingPackage*>(record);
    if (!package) return;
    object_block(package, 9, sizeof(*package));
    Save_GetUnitNodes(package->retained_unit);
}

void Save_GetUnitNodes(void* record) {
    for (auto* unit = static_cast<UNIT*>(record); unit; unit = unit->next) {
        if (SaveBlock_Search(unit)) break;
        object_block(unit, 0x20, sizeof(*unit));
        Save_GetPartNodes(unit->primary_part);
        save_path_nodes(unit->path.head);
        save_unit_list(unit->targets.head);
        Save_GetTrail(unit->local_trail);
        for (auto* order : {&unit->current_order, &unit->next_order}) {
            if (order->kind == 9) Save_GetTrail(order->data.trail.trail);
        }
        Save_GetBuildingPackage(unit->package);
    }
}

void Save_GetTeamData() {
    for (int index = 0; index < 9; ++index) {
        auto* team = &teams()[index];
        block(1, team, 0x28, sizeof(TEAM));
        for (int category = 0; category < 5; ++category)
            Save_GetUnitNodes(team->unit_heads_by_category[category]);
        Save_GetUnitNodes(team->unit_head);
        Save_GetBuildingNodes(team->building_head);
        save_unit_list(team->unit_list.head);
        for (const auto& trail : team->trails) save_waypoints(trail.head);
    }
}

void Save_GetAcceleratedProduction() {
    for (auto& queue : production_queues) {
        block(1, &queue, 0x36, sizeof(queue));
        save_production_buildings(queue.makers);
        save_production_buildings(queue.paused);
    }
    block(1, &production_initialized, 3, 4);
}

void Save_GetTrail(void* record) {
    auto* trail = static_cast<TRAIL*>(record);
    if (!trail) return;
    object_block(trail, 0x1F, sizeof(*trail));
    save_waypoints(trail->head);
}

void SaveGetCriteriaBoolean(void* record) {
    save_boolean(record);
}

void Save_GetIdList(void* record) {
    save_plain_list(record, 0x6B, 0x6C);
}

void Save_GetCriteria(void* record) {
    auto* criteria = static_cast<END_CRITERIA*>(record);
    if (!criteria) return;
    object_block(criteria, 0x58, sizeof(*criteria));
    if (criteria->child) Save_GetCriteria(criteria->child);
    if (criteria->list) {
        if (criteria->kind <= 1) save_boolean(criteria->list);
        else Save_GetIdList(criteria->list);
    }
    Save_RegisterString(criteria->name);
}

void Save_GetConditions(void* record) {
    save_list(record, 0x44, 0x45, 0x46, [](void* value) {
        auto* condition = static_cast<END_CONDITION*>(value);
        object_block(condition, 0x46, sizeof(*condition));
        if (condition->criteria) Save_GetCriteria(condition->criteria);
    });
}

void Save_GetTweakregions(void* record) {
    save_list(record, 0x47, 0x48, 0x49, [](void* region) {
        object_block(region, 0x49, sizeof(EndRegionPriority));
    });
}

void Save_GetSetFlag(void* record) {
    save_payload_list(record, 0x97, 0x98, 0x99, sizeof(EndActionPair));
}

void Save_GetSpecialForcesHave(void* record) {
    save_payload_list(record, 0x94, 0x95, 0x96, sizeof(EndForceRequirement));
}

void Save_GetSpecialForcesTrigger(void* record) {
    save_payload_list(record, 0x4A, 0x4B, 0x4C, sizeof(EndActionPair));
}

void Save_GetSpecialForcesRelease(void* record) {
    save_plain_list(record, 0x69, 0x6A);
}

void Save_GetSpecialForcesGive(void* record) {
    save_payload_list(record, 0x4D, 0x4E, 0x4F, sizeof(EndActionPair));
}

void Save_GetGiveBonusCredits(void* record) {
    save_payload_list(record, 0x50, 0x51, 0x52, sizeof(EndActionPair));
}

void Save_GetGameMsgData(void* record) {
    save_payload_list(record, 0x53, 0x54, 0x55, 0x40);
}

void Save_GetAlliances(void* record) {
    object_block(record, 0x57, 0x20);
}

void Save_GetCondState(void* record) {
    auto* state = static_cast<END_STATE*>(record);
    object_block(state, 0x43, sizeof(*state));
    Save_GetConditions(state->conditions);
    Save_GetTweakregions(state->action_lists[0]);
    Save_GetSetFlag(state->action_lists[1]);
    Save_GetSpecialForcesHave(state->action_lists[2]);
    Save_GetSpecialForcesTrigger(state->action_lists[3]);
    Save_GetSpecialForcesRelease(state->action_lists[4]);
    Save_GetSpecialForcesGive(state->action_lists[5]);
    Save_GetGiveBonusCredits(state->action_lists[6]);
    Save_GetGameMsgData(state->action_lists[7]);
    if (state->allocated_data) Save_GetAlliances(state->allocated_data);
}

void Save_GetConditionTree(void* record) {
    auto* root = static_cast<END_TREE**>(record);
    block(1, root, 0x6D, sizeof(*root));
    auto* tree = *root;
    if (!tree) return;
    object_block(tree, 0x40, sizeof(*tree));
    Save_RegisterString(static_cast<char*>(tree->allocated_data));
    save_list(tree->states, 0x41, 0x42, 0x43, Save_GetCondState);
}

void Save_GetRegions() {
    // The DRSV region section owns this list. The legacy condition graph
    // still needs identities for its edges into the new region records.
    for (auto* node = region_entries->head; node; node = node->next) {
        block(3, node->data, 0x5A, sizeof(REGION));
    }
}

void Save_GetEndconditions() {
    for (unsigned team = 0; team < 9; ++team) {
        Save_GetConditionTree(&g_secondary_condition_trees[team]);
        Save_GetConditionTree(&g_primary_condition_trees[team]);
    }
}

void Save_GetUnitList(void* record) {
    for (auto* node = static_cast<C_LIST_CELL*>(record); node; node = node->next)
        object_block(node, 0x6E, sizeof(*node));
}

void Save_GetCLLDataNodes(void* record) {
    for (auto* node = static_cast<C_LIST_CELL*>(record); node; node = node->next)
        object_block(node, 0x70, sizeof(*node));
}

} // namespace dk
