#include <iostream>
#include <vector>
#include <random>
#include <chrono>
#include <atomic>
#include <string>
#include <pthread.h> 
#include <unistd.h>  //  (usleep)
#include <cstdint>

using namespace std;
using steady_clock = chrono::steady_clock;

enum PhilosState { PENS, FOME, COME };

string stateToStr(PhilosState s) {
    switch(s){
        case PENS: return "PENS";
        case FOME: return "FOME";
        case COME: return "COME";
        default: return "????";
    }
}

//  [HH:MM:SS.mmm]
string format_time(long long ms_total) {
    int h = (ms_total / 3600000);
    int m = (ms_total / 60000) % 60;
    int s = (ms_total / 1000) % 60;
    int msec = ms_total % 1000;
    
    char time_buf[30];
    snprintf(time_buf, sizeof(time_buf), "[%02d:%02d:%02d.%03d]", h, m, s, msec);
    return string(time_buf);
}

int N;
int think_min_ms, think_max_ms, eat_min_ms, eat_max_ms;
atomic<bool> stopFlag(false);
steady_clock::time_point start_time;

vector<pthread_mutex_t> forkMutex;
pthread_mutex_t state_mutex;

vector<bool> forkInUse;
vector<PhilosState> states;
vector<int> meals;

// Acumuladores de temp
vector<chrono::milliseconds> timePens;
vector<chrono::milliseconds> timeFome;
vector<chrono::milliseconds> timeCome;

// Função para imprimir o evento discreto protegido pelo state_mutex
void print_event_locked(int id, const string& old_state, const string& new_state) {
    auto now = steady_clock::now();
    auto ms_total = chrono::duration_cast<chrono::milliseconds>(now - start_time).count();
    
    cout << format_time(ms_total) << " F" << id << ": " << old_state << " > " << new_state << "\n";
    
    cout << "Garfos: ";
    for(int i = 0; i < N; ++i) {
        cout << "[" << (forkInUse[i] ? "X" : "O") << "] ";
    }
    
    cout << "\nFilosofos: ";
    for(int i = 0; i < N; ++i){
        cout << "F" << i << ":" << stateToStr(states[i]);
        if(i + 1 < N) cout << " | ";
    }
    
    cout << "\nRefeicoes: ";
    for(int i = 0; i < N; ++i){
        cout << "F" << i << ":" << meals[i];
        if(i + 1 < N) cout << " | ";
    }
    cout << "\n\n" << flush;
}

void* philosopher_routine(void* arg) {
    int id = (int)(intptr_t)arg;
    int left = id;
    int right = (id + 1) % N;

    int first_fork = min(left, right);
    int second_fork = max(left, right);

    thread_local std::mt19937 rng(
        (unsigned)chrono::high_resolution_clock::now().time_since_epoch().count() 
        ^ id
    );
    uniform_int_distribution<int> think_dist(think_min_ms, think_max_ms);
    uniform_int_distribution<int> eat_dist(eat_min_ms, eat_max_ms);

    auto last_state_change = steady_clock::now();
    PhilosState cur_state = PENS;

    while (!stopFlag.load()) {
        // --- PENSAR ---
        int t_think = think_dist(rng);
        usleep(t_think * 1000); 
        if (stopFlag.load()) break;

        // --- PENSAR > FOME ---
        pthread_mutex_lock(&state_mutex);
        auto now = steady_clock::now();
        timePens[id] += chrono::duration_cast<chrono::milliseconds>(now - last_state_change);
        
        states[id] = FOME;
        cur_state = FOME;
        last_state_change = now;
        print_event_locked(id, "PENS", "FOME");
        pthread_mutex_unlock(&state_mutex);

        // PEGA GARFOS
        pthread_mutex_lock(&forkMutex[first_fork]);
        pthread_mutex_lock(&forkMutex[second_fork]);

        // --- FOME > COME ---
        pthread_mutex_lock(&state_mutex);
        now = steady_clock::now();
        timeFome[id] += chrono::duration_cast<chrono::milliseconds>(now - last_state_change);
        
        forkInUse[left] = true;
        forkInUse[right] = true;
        states[id] = COME;
        cur_state = COME;
        last_state_change = now;
        print_event_locked(id, "FOME", "COME");
        pthread_mutex_unlock(&state_mutex);

        // --- COMER ---
        int t_eat = eat_dist(rng);
        usleep(t_eat * 1000);

        // --- COME > PENSAR ---
        pthread_mutex_lock(&state_mutex);
        now = steady_clock::now();
        timeCome[id] += chrono::duration_cast<chrono::milliseconds>(now - last_state_change);
        
        meals[id]++;
        forkInUse[left] = false;
        forkInUse[right] = false;
        states[id] = PENS;
        cur_state = PENS;
        last_state_change = now;
        print_event_locked(id, "COME", "PENS");
        pthread_mutex_unlock(&state_mutex);

        pthread_mutex_unlock(&forkMutex[second_fork]);
        pthread_mutex_unlock(&forkMutex[first_fork]);
    }

    // Cacular tempo final ao receber terminar de executar as thhreads
    pthread_mutex_lock(&state_mutex);
    auto now = steady_clock::now();
    auto delta = chrono::duration_cast<chrono::milliseconds>(now - last_state_change);
    if(cur_state == PENS) timePens[id] += delta;
    else if(cur_state == FOME) timeFome[id] += delta;
    else if(cur_state == COME) timeCome[id] += delta;
    pthread_mutex_unlock(&state_mutex);

    return nullptr;
}

int main(int argc, char* argv[]){
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    int dur_seconds;

    if(argc == 7){
        N = stoi(argv[1]);
        dur_seconds = stoi(argv[2]);
        think_min_ms = stoi(argv[3]);
        think_max_ms = stoi(argv[4]);
        eat_min_ms = stoi(argv[5]);
        eat_max_ms = stoi(argv[6]);
    } else {
        cerr << "Uso: " << argv[0] 
             << " N duracao_seconds think_min_ms think_max_ms eat_min_ms eat_max_ms\n";
        return 1;
    }

    if(N < 3){
        cerr << "N deve ser >= 3\n";
        return 1;
    }
    if(think_min_ms < 0 || think_max_ms < think_min_ms || 
       eat_min_ms < 0 || eat_max_ms < eat_min_ms){
        cerr << "Faixas de tempo invalidas\n";
        return 1;
    }

    forkMutex.resize(N);
    forkInUse.assign(N, false);
    states.assign(N, PENS);
    meals.assign(N, 0);
    timePens.assign(N, chrono::milliseconds::zero());
    timeFome.assign(N, chrono::milliseconds::zero());
    timeCome.assign(N, chrono::milliseconds::zero());

    // Inicializa mutexes
    pthread_mutex_init(&state_mutex, NULL);
    for(int i = 0; i < N; ++i) {
        pthread_mutex_init(&forkMutex[i], NULL);
    }

    start_time = steady_clock::now();
    
    vector<pthread_t> threads(N);
    for(int i = 0; i < N; ++i) {
        pthread_create(&threads[i], NULL, philosopher_routine, (void*)(intptr_t)i);
    }

    // A thread principal dorme pela duração da simulação
    usleep(dur_seconds * 1000000); 

    // Sinaliza o término e aguarda as threads
    stopFlag.store(true);
    for(int i = 0; i < N; ++i) {
        pthread_join(threads[i], NULL);
    }

    cout << "\n===== RESUMO FINAL =====\n";
    for(int i = 0; i < N; ++i){
        long long ms_pens = chrono::duration_cast<chrono::milliseconds>(timePens[i]).count();
        long long ms_fome = chrono::duration_cast<chrono::milliseconds>(timeFome[i]).count();
        long long ms_come = chrono::duration_cast<chrono::milliseconds>(timeCome[i]).count();

        cout << "F" << i << " refeicoes: " << meals[i]
             << " | tempo PENS: " << format_time(ms_pens)
             << " | tempo FOME: " << format_time(ms_fome)
             << " | tempo COME: " << format_time(ms_come)
             << "\n";
    }
    cout << "=========================\n";

    pthread_mutex_destroy(&state_mutex);
    for(int i = 0; i < N; ++i) {
        pthread_mutex_destroy(&forkMutex[i]);
    }

    return 0;
}