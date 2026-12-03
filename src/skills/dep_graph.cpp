// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <unordered_set>

//add_node - adds a node with no requirements and returns false if it already exists
bool DepGraph::add_node(const std::string& name) {
    if (requires_.count(name) > 0) { //if the node already exists
        return false; //return false meaning the node already exists
    }
    //create an empty requirement list for the new node
    requires_[name] = std::vector<std::string>(); //initialize with an empty vector
    return true;
}

//add_edge - records that from requires to, returns false if from is not a node or the edge already exists
bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    auto it = requires_.find(from); //create an iterator to look up 'from' in the requires_ map
    if (it == requires_.end()) { //from is not a node
        return false; //false means 'from' is not a node
    }
    for (const std::string& req : it->second) {
        if (req == to) { //edge already exists
            return false; //false means the edge already exists
        }
    }
    it->second.push_back(to); //add the edge
    //the code doesn't distinguish failure types
    return true; //true means the edge was successfully added
}

//has_node - true if name is a node
bool DepGraph::has_node(const std::string& name) const {
    return requires_.count(name) > 0; //true if the node exists, false otherwise
}

//node_count - number of nodes
std::size_t DepGraph::node_count() const noexcept {
    return requires_.size(); //number of nodes in the graph
}

//requirements - the direct requirements of name, or an empty list for an unknown name
const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    static const std::vector<std::string> empty; //function-local static empty vector
    auto it = requires_.find(name); //look up name in the requires_ map
    if (it != requires_.end()) { //found
        return it->second; //return the stored list
    }
    return empty; //not found, return the empty vector
}

//order_from - the load order for root (dependencies first, root last), or an error message
bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    if (!has_node(root)) { //check if root is a valid node
        if (error) {
            *error = "unknown: " + root; //set the error message
        } //set the error message if error pointer is provided
        return false; //cannot order from an unknown node
    }
    std::unordered_map<std::string, int> color; //node colors (white=0, gray=1, black=2)
    std::vector<std::string> path; //the current DFS path
    out->clear();
    return dfs(root, color, path, out, error); //return the result of the DFS starting from root
}

//dfs - visits node's requirements depth first, then adds node to *out once it is finished
bool DepGraph::dfs(const std::string& node, std::unordered_map<std::string, int>& color,
                   std::vector<std::string>& path, std::vector<std::string>* out,
                   std::string* error) const {
    color[node] = 1; //mark node as gray meaning it is currently being visited in the DFS path
    path.push_back(node); //add the current node to the DFS path for cycle path
    const std::vector<std::string>& requirements = this->requirements(node); //get the list of requirements for the current node
    for (std::size_t i =0; i < requirements.size(); ++i) { //go through all requirements of the current node
        const std::string& x = requirements[i]; //current requirement
        if (!has_node(x)) { //check 1: if x is not a node
            if (error) {
                *error = "missing: " + x + " (required by " + node + ")";
            }
            return false;
        }
        if (color[x] == 1) { //check 2: if x is gray, this is a cycle
            if (error) { //if error pointer is provided, set the cycle message
                auto it = std::find(path.begin(), path.end(), x);
                std::string message = "cycle: "; //start the cycle message with "cycle: "
                for (; it != path.end(); ++it) { //for each node in the path from x to the end
                    if (it != std::find(path.begin(), path.end(), x)) message += " -> "; //add arrow between nodes, but not before the first one
                    message += *it; //append the node to the message
                }
                message += " -> " + x; //complete the cycle message by appending the starting node at the end
                *error = message;
            }
            return false; //false means there was an error (missing node or cycle)
        }
        if (color[x] == 0) { //check 3: if x is white
            if (!dfs(x, color, path, out, error)) {
                return false;
            }
        }
        //check 4: if x is black, skip it
    }
    color[node] = 2; //color[node] = 2 (black)
    path.pop_back(); //path.pop_back()
    out->push_back(node); //out->push_back(node) (post-order: after everything it requires)
    return true;
}

//dependents - every skill that needs name directly or indirectly, nearest first, then alphabetical
std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    //step 1 (design choice, see dep_graph.h): rebuild the reversed edges from scratch
    // this is for simplicity but is less efficient than maintaining a separate reversed graph all the time
    std::unordered_map<std::string, std::vector<std::string>> required_by;
	for (const auto& entry : requires_) {//for each node and its requirement list
		const std::string& node = entry.first; //skill that has requirements
		const std::vector<std::string>& reqs = entry.second;
		for (std::size_t i = 0; i < reqs.size(); ++i) {
			required_by[reqs[i]].push_back(node); //node depends on reqs[i]
		}
	}
    //step 2: breadth first search one level at a time
    std::unordered_set<std::string> seen; //create a variable to track seen skills
    seen.insert(name); //mark the starting skill as seen to avoid cycles
    std::vector<std::string> current_level = {name}; //initialize the current level with the starting skill
    std::vector<std::string> result; //initialize the result vector to store skills in BFS order
    //BFS loop;
    while (!current_level.empty()) { //while the current level is not empty
        std::vector<std::string> next_level; //initialize the next level vector
        for (const auto& skill : current_level) { //for each skill in the current level
            auto it = required_by.find(skill); //look up the skill in required_by
            if (it != required_by.end()) {
                for (const auto& d : it->second) { //for each dependent of the skill
                    if (seen.find(d) == seen.end()) { //if the dependent has not been seen
                        seen.insert(d); //mark it as seen
                        next_level.push_back(d); //add it to the next level
                    }
                }
            }
        }
        std::sort(next_level.begin(), next_level.end()); //sort the next level alphabetically
        result.insert(result.end(), next_level.begin(), next_level.end()); //add the next level to the result
        current_level = next_level; //move to the next level
    }
    return result;
    //return the result vector containing skills in BFS order
}
