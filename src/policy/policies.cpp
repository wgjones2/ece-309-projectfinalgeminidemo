// src/policy/policies.cpp — YOU IMPLEMENT. Spec §5.2.

#include "policy/policies.h"

#include <utility>

//allowlistpolicy - stores the programs that are allowed to run
AllowlistPolicy::AllowlistPolicy(const std::vector<std::string>& programs) {
    for (const auto& name : programs) { //for each name in programs
        programs_.insert(name); //insert the name into the set
    }
}

//evaluate - allow if the program is on the list, otherwise deny
Decision AllowlistPolicy::evaluate(const CommandRequest& req) {
    //check if the program is in the allowlist
    if (programs_.count(req.program) > 0) { //if there is a program in the allowlist
        return Decision::allow("'" + req.program + "' is on the allowlist", name()); //allow if the program is on the list
    } else { //otherwise, the program is not on the allowlist
        return Decision::deny("'" + req.program + "' is not on the allowlist", name()); //deny if the program is not on the list
    } 
}

ArgumentPatternPolicy::ArgumentPatternPolicy(std::vector<std::string> patterns)
    : patterns_(std::move(patterns)) {}


//evaluate - deny if the full command line contains any forbidden pattern, otherwise allow
Decision ArgumentPatternPolicy::evaluate(const CommandRequest& req) {
    std::string line = req.command_line(); //the program and args joined by spaces
    for (std::size_t i = 0; i < patterns_.size(); ++i) { //for each pattern in patterns_
        const std::string& pattern = patterns_[i]; //get the current pattern as a reference to avoid copying
        if (pattern.empty()) { //ignore empty patterns
            continue;
        }
        //check if the line contains the current pattern
        if (line.find(pattern) != std::string::npos) {
            return Decision::deny("command contains forbidden pattern \"" + pattern + "\"", name());
        }//contains forbidden pattern - continue checking other patterns if not found
    }
    //no forbidden pattern found: allow
    return Decision::allow("no forbidden pattern found", name());
}


//confirmpolicy - stores the programs that need the user to say yes first
ConfirmPolicy::ConfirmPolicy(const std::vector<std::string>& programs) {
    for (const std::string& name : programs) { //for each program name in the input vector
        programs_.insert(name); //insert the program name into the set of programs that need confirmation
    }
}


//evaluate - ask if the program is on the list, otherwise allow
Decision ConfirmPolicy::evaluate(const CommandRequest& req) {
    if (programs_.count(req.program) > 0) { //check if the program is in the set of programs that need confirmation
        return Decision::ask("'" + req.program + "' needs confirmation", name()); //ask for confirmation when listed
    }
    return Decision::allow("'" + req.program + "' does not need confirmation", name()); //allow programs not on the confirm list
}


RateLimitPolicy::RateLimitPolicy(std::size_t max_commands, double window_seconds, const Clock& clock)
    : max_(max_commands), window_(window_seconds), clock_(clock) {}

//evaluate - allow at most max_ requests in any window_ seconds, using a queue of allowed times
Decision RateLimitPolicy::evaluate(const CommandRequest& req) {
	(void)req; //every request counts the same regardless of command text
	const double now = clock_.now_seconds(); //current timestamp from the clock
	while (!times_.empty() && now - times_.front() >= window_) { //drop timestamps that have left the sliding window
		times_.pop();
	}
	if (times_.size() >= max_) { //window is full (also covers max_ == 0)
		return Decision::deny("rate limit: " + std::to_string(max_) + " commands per " + std::to_string(window_) + " s", name());
	}
	times_.push(now); //record this allowed request in the window
	return Decision::allow("under the rate limit", name());
}

std::size_t RateLimitPolicy::tracked() const noexcept { return times_.size(); }
