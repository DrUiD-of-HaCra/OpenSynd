#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "menus/squadselection.h"
#include "fs-kernel/model/ped.h"

TEST_CASE("IPA click and drag use the same selected living squad slots", "[kernel][P50]") {
    fs_knl::PedInstance first(27,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    fs_knl::PedInstance third(93,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    fs_knl::PedInstance fourth(11,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    for(auto* ped : {&first,&third,&fourth}) ped->setStartHealth(16,true);
    fs_knl::Squad squad; squad.setMember(0,&first); squad.setMember(2,&third); squad.setMember(3,&fourth);
    SquadSelection selection; selection.setSquad(&squad); selection.selectAgent(2,true);
    const auto channel=GENERATE(IPAStim::Adrenaline,IPAStim::Perception,IPAStim::Intelligence);
    auto dose=[&](fs_knl::PedInstance& ped) {
        return channel==IPAStim::Adrenaline ? ped.adrenaline().amount() :
               channel==IPAStim::Perception ? ped.perception().amount() : ped.intelligence().amount();
    };
    selection.setIPAFromAgent(0,channel,80); // click
    REQUIRE(dose(first)==80); REQUIRE(dose(third)==80); REQUIRE(dose(fourth)==50);
    selection.setIPAFromAgent(2,channel,20); // drag from another selected agent
    REQUIRE(dose(first)==20); REQUIRE(dose(third)==20);
    selection.setIPAFromAgent(3,channel,100); // unselected agent remains independent
    REQUIRE(dose(first)==20); REQUIRE(dose(third)==20); REQUIRE(dose(fourth)==100);
    third.setHealth(0); selection.setIPAFromAgent(0,channel,60);
    REQUIRE(dose(first)==60); REQUIRE(dose(third)==20);
    selection.setIPAFromAgent(2,channel,90); // stale selected dead slot
    selection.setIPAFromAgent(1,channel,90); // empty slot
    selection.setIPAFromAgent(4,channel,90); // invalid slot
    REQUIRE(dose(first)==60); REQUIRE(dose(third)==20); REQUIRE(dose(fourth)==100);
    REQUIRE(first.adrenaline().amount()==(channel==IPAStim::Adrenaline ? 60 : 50));
    SquadSelection empty; empty.setIPAFromAgent(0,channel,90);
    REQUIRE_FALSE(empty.selfDestructActive(nullptr));
}

TEST_CASE("Removing the active leader never promotes an unselected agent", "[kernel][P55]") {
    fs_knl::PedInstance first(1,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    fs_knl::PedInstance second(2,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    fs_knl::PedInstance fourth(4,nullptr,fs_knl::PedInstance::kPedTypeAgent,true,128);
    for(auto* ped : {&first,&second,&fourth}) ped->setStartHealth(16,true);
    fs_knl::Squad squad; squad.setMember(0,&first); squad.setMember(1,&second); squad.setMember(3,&fourth);
    SquadSelection selection; selection.setSquad(&squad); selection.selectAgent(3,true);
    selection.selectAgent(0,true);
    REQUIRE(selection.getLeaderSlot()==3);
    REQUIRE(selection.leader()==&fourth);
    REQUIRE_FALSE(selection.isAgentSelected(1));
    selection.clear(); REQUIRE_FALSE(selection.selfDestructActive(nullptr));
}
