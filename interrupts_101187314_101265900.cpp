#include "interrupts.hpp"
#include <queue>
#include <sstream>
#include <fstream>
#include <vector>
#include <string>
#include <iostream>

struct memory_part {
    unsigned int part_number;
    unsigned int size;
    std::string code;
};

struct pcb_process {
    std::string state;
    unsigned int PID;
    unsigned int PC;
    std::vector<int> CPU_reg;
    std::vector<int> IO_allocated;
    unsigned int memory_part;
    unsigned int size;
    std::string program_name;
};

struct external_file {
    std::string name;
    unsigned int size;
};

std::string scheduler(int time) {
    return std::to_string(time) + ", 0 ,scheduler called\n";
}

std::vector<external_file> load_external_files() {
    std::string trace;
    std::ifstream file("external_files.txt");
    std::vector<external_file> external_files;
    while (std::getline(file, trace)) {
        std::vector<std::string> tokens = split_delim(trace, ", ");
        external_file temp_file;
        temp_file.name = tokens[0];
        temp_file.size = std::stoi(tokens[1]);
        external_files.push_back(temp_file);
    }
    return external_files;
}

int find_PCB_index(const std::vector<pcb_process>& PCB, unsigned int PID) {
    for (size_t i = 0; i < PCB.size(); ++i)
        if (PCB[i].PID == PID) return i;
    return -1;
}

unsigned int get_next_free_PID(const std::vector<pcb_process>& PCB) {
    unsigned int pid = 0;
    while (true) {
        bool found = false;
        for (const auto& p : PCB) {
            if (p.PID == pid) { found = true; break; }
        }
        if (!found) return pid;
        pid++;
    }
}

int find_free_partition(memory_part user_space[], unsigned int size) {
    for (int i = 0; i < 6; ++i) {
        if (user_space[i].code.empty() && user_space[i].size >= size) {
            return i;
        }
    }
    std::cerr << "Error: No free partition found for size " << size << std::endl;
    std::terminate();
}

void snapshot_system_status(int time, const std::string& trace_line, const std::vector<pcb_process>& PCB, std::string &system_status) {
    std::cout << trace_line;
    system_status += "time: " + std::to_string(time) + "; current trace: " + trace_line + "\n";
    
    
    system_status += "+------------------------------------------------------+\n";
    system_status += "| PID |program name |partition number | size | state |\n";
    system_status += "+------------------------------------------------------+\n";

    for (const auto& p : PCB) {
        system_status += "| " + std::to_string(p.PID) + " | "
                        + p.program_name + " | "
                        + std::to_string(p.memory_part) + " | "
                        + std::to_string(p.size) + " | "
                        + p.state + " |\n";
    }
    system_status += "+------------------------------------------------------+\n";
}

void execute_program(const std::string &trace, std::vector<pcb_process> &PCB,
                     memory_part user_space[], std::vector<external_file> &external_files,
                     std::string &execution, int &time, std::string &system_status,
                     unsigned int &current_PID, char** argv)
{
    std::vector<std::string> tokens = split_delim(trace, ", ");
    std::string cmd = tokens[0];

    if (cmd.substr(0, 4) == "EXEC") {
        std::string program_name = cmd.substr(5);
        unsigned int size = 0;

        // Find program size
        for (const auto& file : external_files) {
            if (file.name == program_name) {
                size = file.size;
                break;
            }
        }
        if (size == 0) return;

        // Kernel mode transition
        execution += std::to_string(time) + ", 1, switch to kernel mode\n"; time += 1;
        execution += std::to_string(time) + ", 10, context saved\n"; time += 10;
        execution += std::to_string(time) + ", 1, find vector 3 in memory position 6\n"; time += 1;
        execution += std::to_string(time) + ", 1, obtain ISR address\n"; time += 1;
        execution += std::to_string(time) + ", " + std::to_string(size) +
                     ", Program is " + std::to_string(size) + " Mb large\n";

        int part = find_free_partition(user_space, size);
        user_space[part].code = program_name;

        int index = find_PCB_index(PCB, current_PID);
        PCB[index].memory_part = part;
        PCB[index].size = size;
        PCB[index].program_name = program_name;
        PCB[index].state = "running";

        // Mark parent waiting if not init
        if (current_PID != 0) {
            int parent_index = find_PCB_index(PCB, 0);
            if (parent_index != -1)
                PCB[parent_index].state = "waiting";
        }

        // Execute the program file
        std::ifstream prog_file(program_name + ".txt");
        if (!prog_file.is_open()) return;
        std::string prog_line;
        bool is_child = false;
        bool skip_block = false;

        while (std::getline(prog_file, prog_line)) {
            auto line_tokens = split_delim(prog_line, ", ");
            std::string op = line_tokens[0];
            int val = (line_tokens.size() > 1) ? std::stoi(line_tokens[1]) : 0;

            if (op == "CPU") {
                execution += std::to_string(time) + ", " + std::to_string(val) + ", CPU Execution\n";
                time += val;
            }
            else if (op == "SYSCALL") {
                execution += std::to_string(time) + ", 1, switch to kernel mode\n"; time += 1;
                execution += std::to_string(time) + ", 10, context saved\n"; time += 10;
                execution += std::to_string(time) + ", 1, find vector " + std::to_string(val) +
                             " in memory position " + std::to_string(val * 2) + "\n"; time += 1;
                execution += std::to_string(time) + ", 1, obtain ISR address\n"; time += 1;
                execution += std::to_string(time) + ", 1, load ISR address into PC\n"; time += 1;

                std::ifstream device_table(argv[3]);
                std::string device_line;
                int current_line = 1;
                while (std::getline(device_table, device_line)) {
                    if (current_line == val) break;
                    current_line++;
                }
                device_table.close();

                execution += std::to_string(time) + ", " + device_line + ", SYSCALL ISR\n";
                time += std::stoi(device_line);
                execution += std::to_string(time) + ", 1, IRET\n";
                time += 1;
            }
            else if (op == "FORK") {
                pcb_process child = PCB[index];
                unsigned int new_pid = PCB.size();
                child.PID = new_pid;
                child.state = "waiting";
                child.program_name = PCB[index].program_name;
                PCB.push_back(child);
                is_child = true;

                execution += std::to_string(time) + ", " + std::to_string(val) + ", FORK new process PID " + std::to_string(new_pid) + "\n";
                time += val;
                snapshot_system_status(time, prog_line, PCB, system_status);
            }
            else if (op == "IF_CHILD") {
                skip_block = !is_child;
            }
            else if (op == "IF_PARENT") {
                skip_block = is_child;
            }
            else if (op == "ENDIF") {
                skip_block = false;
            }
            else if (op == "EXEC" && !skip_block) {
                std::string next_prog = line_tokens[1];
                unsigned int next_size = 0;
                for (const auto& file : external_files) {
                    if (file.name == next_prog) { next_size = file.size; break; }
                }
                if (next_size == 0) continue;

                execution += std::to_string(time) + ", 1, switch to kernel mode\n"; time += 1;
                execution += std::to_string(time) + ", 10, context saved\n"; time += 10;
                execution += std::to_string(time) + ", 1, find vector 3 in memory position 6\n"; time += 1;
                execution += std::to_string(time) + ", 1, obtain ISR address\n"; time += 1;

                int next_part = find_free_partition(user_space, next_size);
                user_space[next_part].code = next_prog;

                PCB[index].memory_part = next_part;
                PCB[index].size = next_size;
                PCB[index].program_name = next_prog;
                PCB[index].state = "running";

                // Recursive exec of next program
                snapshot_system_status(time, prog_line, PCB, system_status);
                execute_program("EXEC " + next_prog, PCB, user_space, external_files, execution, time, system_status, current_PID, argv);
                return;
            }
            else if (!skip_block) {
                execution += std::to_string(time) + ", 1, " + prog_line + "\n";
                time += 1;
            }
        }

        prog_file.close();
        snapshot_system_status(time, trace, PCB, system_status);
    }
}



int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: ./interrupts init.txt vector_table.txt device_table.txt\n";
        return 1;
    }

    auto [vectors, delays] = parse_args(argc, argv);
    std::string trace, execution, system_status;
    int time = 0;

    std::vector<external_file> external_files = load_external_files();
    memory_part user_space[6] = { {0,40,""}, {1,25,""}, {2,15,""}, {3,10,""}, {4,8,""}, {5,2,""} };
    std::vector<pcb_process> PCB;

    // Load init from argv[1]
    std::ifstream init_file(argv[1]);
    if (!init_file.is_open()) {
        std::cerr << "Error: could not open init file " << argv[1] << std::endl;
        return 1;
    }

    pcb_process init;
    init.state = "running";
    init.PID = 0;
    init.size = 1;
    init.memory_part = 5;
    init.PC = 0;
    init.program_name = std::string(argv[1]).substr(0, std::string(argv[1]).find('.'));
    PCB.push_back(init);
    user_space[5].code = init.program_name;

    unsigned int current_PID = 0;
    unsigned int parent_PID = 0;

    std::queue<std::string> exec_queue;
    while (std::getline(init_file, trace)) exec_queue.push(trace);
    init_file.close();

    while (!exec_queue.empty()) {
        trace = exec_queue.front();
        exec_queue.pop();

        std::vector<std::string> tokens = split_delim(trace, ", ");

        if (tokens[0] == "FORK") {
            execution += std::to_string(time) + ", 1, switch to kernel mode\n";
            time += 1;
            execution += std::to_string(time) + ", 10, context saved\n";
            time += 10;
            execution += std::to_string(time) + ", 1, find vector 2 in memory position 4\n";
            time += 1;
            execution += std::to_string(time) + ", 1, obtain ISR address\n";
            time += 1;
            execution += std::to_string(time) + ", 10, cloning the PCB\n";
            time += 10;

            int parent_index = find_PCB_index(PCB, current_PID);
            parent_PID = current_PID;
            PCB[parent_index].state = "waiting";

            pcb_process child = PCB[parent_index];
            child.PID = get_next_free_PID(PCB);
            child.state = "running";
            child.memory_part = find_free_partition(user_space, 1);
            PCB.push_back(child);
            current_PID = child.PID;

            snapshot_system_status(time, trace, PCB, system_status);
            execution += scheduler(time);
            execution += std::to_string(time) + ", 1, IRET\n";
            time += 1;
        }
        else if (tokens[0].substr(0,4) == "EXEC") {
            execute_program(trace, PCB, user_space, external_files, execution, time, system_status, current_PID, argv);
            if (current_PID != 0 && PCB.size() == 2) {
                current_PID = 0;
            }
        }
    }

    write_output(execution, "execution.txt");
    write_output(system_status, "system_status.txt");
    return 0;
}
