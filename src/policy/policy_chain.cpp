// src/policy/policy_chain.cpp — YOU IMPLEMENT. Spec §5.3.

#include "policy/policy_chain.h"

#include <utility>

//add - adds a child policy to the end of the chain, returns false for nullptr
bool PolicyChain::add(std::unique_ptr<Policy> child) { 
    if (child == nullptr) { //if the child is nullptr
        return false; //return false which means the child was not added because it is nullptr
    } //otherwise, the child is valid and will be added to the chain
    children_.push_back(std::move(child)); //move the child pointer onto the end of the chain
    return true; //return true to indicate the child was successfully added
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

//evaluate - runs the children in order: the first deny stops the chain, otherwise the first ask wins, otherwise allow
Decision PolicyChain::evaluate(const CommandRequest& req) {
	if (children_.empty()) { //empty chain denies by default
		return Decision::deny("empty chain denies by default", name());
	}
	Decision first_ask; //stores the first Ask decision seen so far
	bool found_ask = false; //tracks whether any child returned Ask
	for (const auto& child : children_) { //evaluate children in the order added
		Decision decision = child->evaluate(req); //nested chains already return the leaf policy's decision
		if (decision.kind == Decision::Kind::Deny) { //first Deny short-circuits the rest of the chain
			return decision; //return the Deny decision immediately, short-circuiting the rest of the chain
		}
		if (decision.kind == Decision::Kind::Ask && !found_ask) { //keep the first Ask decision unchanged
			first_ask = decision; //store the first Ask decision
			found_ask = true; //mark that we have found the first Ask decision
		}
	}
	if (found_ask) { //no child denied, so return the first Ask
		return first_ask;
	}
	return Decision::allow("every policy allowed it", name());
}
