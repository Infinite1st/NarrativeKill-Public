#include "../src/Policy.h"
#include <iostream>
using namespace narrative;
int main() {
    int errors = 0;
    auto check = [&](bool yes, const char* message) {
        if (!yes) { std::cerr << message << '\n'; ++errors; }
    };
    check(HasNarration("Hello *waves*"), "mixed narration");
    check(HasNarration("*сломал шею*"), "Russian narration");
    check(!HasNarration("hello"), "ordinary chat excluded");
    check(!HasNarration("*unfinished"), "unmatched marker excluded");
    check(!HasNarration("**"), "empty marker excluded");
    Json typed = {{"type","dialogue_player_text"},{"id",1},{"originatingActor",42},
        {"data",Json{{"input",{{"source","typed"},{"raw","*I kill Nazeem.*"},{"transformed",false}}}}}};
    check(ParseStoredInput(typed,1234).has_value(), "typed narration");
    Json speech = typed; speech["id"]=2; speech["data"]["input"]["raw"]="hello";
    Json npc = typed; npc["id"]=3; npc["originatingActor"]=43;
    auto recent = LatestPlayerEvent(Json::array({npc,speech,typed}),42);
    check(recent && !ParseStoredInput(*recent,1234), "newer ordinary speech invalidates old narration");
    typed["data"]["input"]["transformed"]=true;
    check(!ParseStoredInput(typed,1234), "transformed input rejected");
    typed["data"]["input"]["transformed"]=false;
    typed["data"]["input"]["source"]="generated";
    check(!ParseStoredInput(typed,1234), "generated input rejected");
    check(ParseTarget(R"({"target":"Nazeem"})") == "Nazeem", "valid action target");
    check(!ParseTarget(R"({"target":123})"), "invalid target rejected");
    std::vector<Candidate> c{{1234,"Nazeem"},{2345,"Guard"},{3456,"Guard"},{20,"Player"}};
    check(ResolveTarget("Nazeem",0,c) == 1234,"unique name resolved");
    check(!ResolveTarget("Guard",0,c),"ambiguous name rejected");
    check(ResolveTarget("addressed",2345,c) == 2345,"addressed target resolved");
    check(!ResolveTarget("addressed",0,c),"unaddressed rejected");
    check(!ResolveTarget("Player",20,c),"player rejected");
    check(ParseApproval(R"({"ticket":"12","choice":"kill"})") == std::pair<std::uint64_t,bool>{12,true},"approved choice");
    check(ParseApproval(R"({"ticket":"12","choice":"cancel"})") == std::pair<std::uint64_t,bool>{12,false},"cancel choice");
    check(!ParseApproval(R"({"ticket":"12","choice":"yes"})"), "unknown choice rejected");
    Json candidates = Json::array({{{"id",1234},{"name","Nazeem"}},{{"id",2345},{"name","Guard"}}});
    check(ParseChoice(R"({"result":"kill","target":1234})", candidates) == 1234,"valid classifier result");
    check(!ParseChoice(R"({"result":"none","target":0})", candidates),"none result is not actionable");
    check(!ParseChoice(R"({"result":"kill","target":9999})", candidates),"unknown target rejected");
    check(!ParseChoice(R"({"result":"kill","target":20})", candidates),"player rejected");
    check(!ParseChoice(R"({"result":"kill","target":"1234"})", candidates),"string id rejected");
    check(!ParseChoice(R"({"result":"kill","target":1234,"extra":true})", candidates),"unexpected field rejected");
    return errors ? 1 : 0;
}
