#include <iostream>
#include <deque>
#include <vector>
#include <random>
#include <chrono>
#include <atomic>
#include <string>
#include <pthread.h>
#include <unistd.h> 

using namespace std;
using steady_clock = chrono::steady_clock;

int numCadeiras;
int atMin, atMax;
int duracaoSeg;

deque<int> fila;
int atendidos = 0, desistentes = 0;
int clienteAtual = -1;
bool barberDorme = true;


pthread_mutex_t mtx; //mutex para dar lock e trancar ou unlok para destrancar
pthread_cond_t cv; //variavel de condição da cpu do barbeiro
atomic<bool> stopFlag(false); //qnd o tempo acaba ele vira true
steady_clock::time_point start_time;

//n aleatório
int rand_between(int lo, int hi){
    thread_local mt19937 rng(
        (unsigned)chrono::high_resolution_clock::now().time_since_epoch().count() 
        ^ (unsigned long)pthread_self()
    );
    uniform_int_distribution<int> dist(lo, hi);
    return dist(rng);
}

// Cout
void print_event_locked(const string& message) {
    auto now = steady_clock::now();
    auto ms_total = chrono::duration_cast<chrono::milliseconds>(now - start_time).count();
    
    int h = (ms_total / 3600000);
    int m = (ms_total / 60000) % 60;
    int s = (ms_total / 1000) % 60;
    int msec = ms_total % 1000;
    
    char time_buf[30];
    snprintf(time_buf, sizeof(time_buf), "[%02d:%02d:%02d.%03d]", h, m, s, msec);
    
    cout << time_buf << " " << message << "\n";
    cout << "Barbeiro: " << (barberDorme ? "DORME" : ("ATENDE C" + to_string(clienteAtual))) << "\n";
    
    cout << "Fila: [";
    int em_espera = fila.size();
    for(int i = 0; i < numCadeiras; ++i){
        cout << (i < em_espera ? "#" : ".");
    }
    cout << "] (" << em_espera << "/" << numCadeiras << ")";
    
    if(em_espera > 0) {
        cout << " ->";
        for(int c : fila) cout << " C" << c;
    }
    cout << "\n";
    
    cout << "Contadores: atendidos = " << atendidos 
         << " | desistentes = " << desistentes 
         << " | em espera = " << em_espera << "\n\n" << flush;
}

// Rotina da Thread do Barbeiro
void* barbeiro_routine(void* arg) {
    while (!stopFlag.load()) { //while q fica até o stopflag ser true p parar a bnaerbearia
        int id_cliente = -1;
        
        pthread_mutex_lock(&mtx); //tranca e começa a olhar para as csaderiras
        
        while (fila.empty() && !stopFlag.load()) {
            barberDorme = true;
            pthread_cond_wait(&cv, &mtx); //função que vai ter a variavel de condicao e o mnutex
        }
        
        //tempo e fila vazios
        if (stopFlag.load() && fila.empty()) {
            pthread_mutex_unlock(&mtx);
            break;
        }
        
        //pega cliente
        if (!fila.empty()) {
            id_cliente = fila.front(); //pega e tira o cliente
            fila.pop_front();
            clienteAtual = id_cliente;
            barberDorme = false;
            print_event_locked("Barbeiro iniciou atendimento do cliente C" + to_string(id_cliente));
        }
        pthread_mutex_unlock(&mtx); //destranca o mutex (aqui que te falei no whats) 
        
        //tempo de atendimento
        if (id_cliente != -1) {
            usleep(rand_between(atMin, atMax) * 1000);
            
            pthread_mutex_lock(&mtx);
            atendidos++;
            if (fila.empty()) {
                barberDorme = true;
                clienteAtual = -1;
            }
            print_event_locked("Barbeiro concluiu atendimento do cliente C" + to_string(id_cliente));
            pthread_mutex_unlock(&mtx);
        }
    }
    return nullptr;
}

//cada cliente é uma thread nova independente.
void* cliente_routine(void* arg) {
    int id = (int)(intptr_t)arg;
    
    pthread_mutex_lock(&mtx);
    if (stopFlag.load()) {
        pthread_mutex_unlock(&mtx);
        return nullptr;
    }

    if ((int)fila.size() < numCadeiras) {
        fila.push_back(id);
        print_event_locked("Cliente C" + to_string(id) + " chegou e entrou na fila");
        pthread_cond_signal(&cv); // Acorda o barbeiro
    } else {
        desistentes++;
        print_event_locked("Cliente C" + to_string(id) + " chegou, mas desistiu por falta de cadeira");
    }
    pthread_mutex_unlock(&mtx);
    
    return nullptr;
}

int main(int argc, char* argv[]) {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    int chegadaMin, chegadaMax;

    if (argc == 7) {
        numCadeiras = stoi(argv[1]);
        chegadaMin  = stoi(argv[2]);
        chegadaMax  = stoi(argv[3]);
        atMin       = stoi(argv[4]);
        atMax       = stoi(argv[5]);
        duracaoSeg  = stoi(argv[6]);
    } else {
        cerr << "Uso: ./barbeiro cadeiras chegada_min chegada_max atend_min atend_max duracao_seg\n";
        return 1;
    }


    pthread_mutex_init(&mtx, NULL);
    pthread_cond_init(&cv, NULL);

    start_time = steady_clock::now();
    auto end_time = start_time + chrono::seconds(duracaoSeg);
    
    pthread_t tBarbeiro;
    vector<pthread_t> clientes;
    int cliente_id = 1;

    // Cria a thread do barbeiro
    pthread_create(&tBarbeiro, NULL, barbeiro_routine, NULL);

    //threads dos clientes
    while (steady_clock::now() < end_time) {
        int espera = rand_between(chegadaMin, chegadaMax);
        usleep(espera * 1000);
        
        if (steady_clock::now() >= end_time) break;
        
        pthread_t tCliente;
        // Criação de UMA thread por cliente
        if (pthread_create(&tCliente, NULL, cliente_routine, (void*)(intptr_t)cliente_id) == 0) {
            clientes.push_back(tCliente);
            cliente_id++;
        }
    }

    // Finaliza sim
    stopFlag.store(true);
    
    pthread_mutex_lock(&mtx);
    pthread_cond_broadcast(&cv); // Acorda barbeiro preso no wait
    pthread_mutex_unlock(&mtx);
    
    // Aguarda conclusão das threads
    pthread_join(tBarbeiro, NULL);
    for (pthread_t& t : clientes) {
        pthread_join(t, NULL);
    }

    // Limpeza POSIX
    pthread_mutex_destroy(&mtx);
    pthread_cond_destroy(&cv);

    // Resumo
    cout << "\n=== RESUMO FINAL ===\n";
    cout << "Clientes atendidos: " << atendidos << "\n";
    cout << "Clientes desistentes: " << desistentes << "\n";
    cout << "Clientes restantes em espera (não atendidos): " << fila.size() << "\n";
    cout << "====================\n";

    return 0;
}