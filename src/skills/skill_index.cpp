// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <utility>

namespace {
//worse_score - functor passed to top_k, returns true when pair a is worse than pair b
//each pair is (score, doc_id): a lower score is worse, and with equal scores the larger doc_id is worse
struct WorseScore {
    bool operator()(const std::pair<std::size_t, std::size_t>& a,
                    const std::pair<std::size_t, std::size_t>& b) const {
        if (a.first < b.first) { //a has a lower score, so it is worse
            return true;
        }
        if (a.first == b.first) { //scores are equal, compare doc_id (larger doc_id is worse)
            return (a.second > b.second);
        }
        if (a.first > b.first) { //a has a higher score, so it is not worse
            return false;
        }//otherwise, return false
        return false;
    }
};
}

//add - adds doc_id to the posting list of every distinct word in text
void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    for (const auto& word : unique_tokens(text)) { //for each word in unique_tokens(text) (unique, so a repeated word only posts doc_id once)
        postings_[std::string(word)].push_back(doc_id); //create or append to the posting list for this word
}
}

//postings - the posting list for a word, or nullptr if no document has it
const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    auto it = postings_.find(std::string(word)); //convert string_view to std::string for C++17 map lookup
	if (it == postings_.end()) { //no document contains this word
		return nullptr; //meaning no posting list exists for this word
	}
	return &it->second; //return address of the stored posting list
}

//word_count - number of distinct words in the index
std::size_t SkillIndex::word_count() const noexcept {
    return postings_.size(); //literally just that
}

//search - up to k doc ids that share the most distinct words with the query, best first
std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0) { //k being 0 means no results are requested
        return {}; //return an empty vector
    }
    
    std::unordered_map<std::size_t, std::size_t> score; //doc_id -> how many distinct query words it contains

    for (const auto& word : unique_tokens(query)) { //go through each distinct query word
        const auto* list = postings(word); //get the posting list for this word
        if (list == nullptr) { //no documents contain this word
            continue; //skip it
        }
        for (const auto& doc_id : *list) { //for each document containing this word
            score[doc_id]++; //increment its score
        }
    }

    if (score.empty()) { //no matches found
        return {}; //return an empty vector
    }

    std::vector<std::pair<size_t, size_t>> pairs; //vector of (score, doc_id) pairs
    for (const auto& [doc_id, s] : score) { // 
        pairs.emplace_back(s, doc_id); //store as (score, doc_id)
    }

    auto best = top_k(pairs, k, WorseScore()); //get the top k best matches
    std::vector<std::size_t> result; //result vector
    for (const auto& p : best) {
        result.push_back(p.second); //push the doc_id
    }

    return result; //return the final result vector containing the top k doc_ids
}
