//#define _CRT_SECURE_NO_WARNINGS
//#include <windows.h>
//#include <stdio.h>
//#include <vector>
//
//const int NUM_PHIL = 5;
//
//enum State { T, E };
//
//// --- Глобальные данные ---
//CRITICAL_SECTION cs;                 // защита состояний, очереди и вывода
//State states[NUM_PHIL];              // состояния философов
//HANDLE semPhilos[NUM_PHIL];          // семафоры для каждого философа
//HANDLE semRequest;                   // семафор для сигнализации управляющему о новых запросах
//volatile bool finished = false;      // флаг: время TOTAL вышло — новые переходы в E запрещены
//DWORD startTime = 0;
//int TOTAL = 0;                       // ms
//int PHIL = 0;                        // ms (минимальное время в каждом состоянии)
//
//std::vector<int> queueReq;           // очередь запросов (FIFO)
//
//// Текущее время от старта
//DWORD now_ms() {
//    return GetTickCount() - startTime;
//}
//
//// Печать перехода состояния
//void printTransition(int id, State oldS, State newS) {
//    EnterCriticalSection(&cs);
//    printf("%lu:%d:%c->%c\n",
//        (unsigned long)now_ms(),
//        id + 1,
//        oldS == T ? 'T' : 'E',
//        newS == T ? 'T' : 'E');
//    LeaveCriticalSection(&cs);
//}
//
//// Проверка возможности поесть (левый и правый сосед не едят)
//bool canEat(int id) {
//    int left = (id + NUM_PHIL - 1) % NUM_PHIL;
//    int right = (id + 1) % NUM_PHIL;
//    return states[left] != E && states[right] != E;
//}
//
//// --- Поток философа ---
//DWORD WINAPI philosopherProc(LPVOID arg) {
//    int id = (int)(SIZE_T)arg;
//
//    while (true) {
//        // Думать минимум PHIL мс
//        Sleep(PHIL);
//
//        EnterCriticalSection(&cs);
//        DWORD elapsed = now_ms();
//        bool localFinished = finished;
//        LeaveCriticalSection(&cs);
//
//        // Проверка оставшегося времени
//        if (localFinished || elapsed + PHIL > (DWORD)TOTAL) break;
//
//        // Запрашиваем еду
//        EnterCriticalSection(&cs);
//        if (!finished) queueReq.push_back(id);
//        LeaveCriticalSection(&cs);
//
//        ReleaseSemaphore(semRequest, 1, NULL); // сигнал управляющему
//
//        // Ждём разрешения, максимум до конца TOTAL+PHIL
//        DWORD waitTime = TOTAL + PHIL - now_ms();
//        if (waitTime > 0) {
//            DWORD res = WaitForSingleObject(semPhilos[id], waitTime);
//            if (res != WAIT_OBJECT_0) break; // таймаут или ошибка
//        }
//        else break;
//
//        // После пробуждения проверяем, не вышло ли время
//        EnterCriticalSection(&cs);
//        elapsed = now_ms();
//        if (elapsed + PHIL > (DWORD)TOTAL) {
//            LeaveCriticalSection(&cs);
//            break;
//        }
//        if (!canEat(id)) {
//            LeaveCriticalSection(&cs);
//            continue;
//        }
//        State oldS = states[id];
//        states[id] = E;
//        LeaveCriticalSection(&cs);
//
//        printTransition(id, oldS, E);
//
//        Sleep(PHIL); // едим
//
//        EnterCriticalSection(&cs);
//        oldS = states[id];
//        states[id] = T;
//        states[id] = T;
//        LeaveCriticalSection(&cs);
//
//        printTransition(id, oldS, T);
//
//        ReleaseSemaphore(semRequest, 1, NULL); // уведомляем менеджера
//    }
//
//    return 0;
//}
//
//// --- Поток управляющего ---
//DWORD WINAPI managerProc(LPVOID) {
//    while (true) {
//        WaitForSingleObject(semRequest, INFINITE);
//
//        EnterCriticalSection(&cs);
//        bool anyEating = false;
//        for (int i = 0; i < NUM_PHIL; ++i) if (states[i] == E) anyEating = true;
//
//        if (finished && queueReq.empty() && !anyEating) {
//            LeaveCriticalSection(&cs);
//            break;
//        }
//
//        // Обрабатываем очередь
//        int initialSize = (int)queueReq.size();
//        for (int i = 0; i < initialSize; ++i) {
//            int pid = queueReq.front();
//            queueReq.erase(queueReq.begin());
//
//            if (canEat(pid)) {
//                ReleaseSemaphore(semPhilos[pid], 1, NULL);
//            }
//            else {
//                queueReq.push_back(pid);
//            }
//        }
//
//        LeaveCriticalSection(&cs);
//    }
//
//    return 0;
//}
//
//// --- main ---
//int main(int argc, char* argv[]) {
//    if (argc != 3) {
//        printf("Usage: phil TOTAL PHIL\n");
//        return 1;
//    }
//
//    TOTAL = atoi(argv[1]);
//    PHIL = atoi(argv[2]);
//
//    InitializeCriticalSection(&cs);
//
//    for (int i = 0; i < NUM_PHIL; ++i) states[i] = T;
//
//    semRequest = CreateSemaphore(NULL, 0, 1000, NULL);
//    for (int i = 0; i < NUM_PHIL; ++i)
//        semPhilos[i] = CreateSemaphore(NULL, 0, 1, NULL);
//
//    HANDLE hManager = CreateThread(NULL, 0, managerProc, NULL, 0, NULL);
//    HANDLE hPhilos[NUM_PHIL];
//    for (int i = 0; i < NUM_PHIL; ++i)
//        hPhilos[i] = CreateThread(NULL, 0, philosopherProc, (LPVOID)(SIZE_T)i, 0, NULL);
//
//    startTime = GetTickCount();
//
//    Sleep(TOTAL);
//    EnterCriticalSection(&cs);
//    finished = true;
//    LeaveCriticalSection(&cs);
//
//    ReleaseSemaphore(semRequest, 1, NULL); // разбудить менеджера
//    for (int i = 0; i < NUM_PHIL; ++i)
//        ReleaseSemaphore(semPhilos[i], 1, NULL); // разбудить философов
//
//    // Ждём завершения всех потоков
//    WaitForMultipleObjects(NUM_PHIL, hPhilos, TRUE, INFINITE);
//    WaitForSingleObject(hManager, INFINITE);
//
//    for (int i = 0; i < NUM_PHIL; ++i) {
//        CloseHandle(semPhilos[i]);
//        CloseHandle(hPhilos[i]);
//    }
//    CloseHandle(semRequest);
//    CloseHandle(hManager);
//
//    DeleteCriticalSection(&cs);
//
//    return 0;
//}
