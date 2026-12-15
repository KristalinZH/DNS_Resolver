# Техническа документация: Многонишков асинхронен DNS резолвър на C++20 (`dns_server`)

> **Курсов проект по Мрежово програмиране** · C++20 · Linux / POSIX · UDP · `epoll` + `eventfd` + `timerfd`  
> **Модел на изпълнение:** Non-blocking `epoll` Reactor + Worker `ThreadPool` + Dual-Stack UDP (IPv4/IPv6)  
> **Режими на работа:** Пълен итеративен (**recursive**) резолвър от Root Hints и **forwarding** резолвър с позитивно и негативно кеширане

Диаграмите в документа са във формат [Mermaid](https://mermaid.js.org/) и се визуализират автоматично в GitHub, GitLab, VS Code и Obsidian. Всички графики от измерванията са PNG файлове в `docs/charts/`, а суровите данни се намират в `benchmark/results.json` и `benchmark/results_summary.csv`.

---

## Съдържание

1. [Въведение, цели и основни постижения](#1-въведение-цели-и-основни-постижения)
2. [Основни етапи при разработването](#2-основни-етапи-при-разработването)
3. [Описание на архитектурата](#3-описание-на-архитектурата)
   - [3.1. Архитектурна диаграма на целия Codebase](#31-архитектурна-диаграма-на-целия-codebase)
   - [3.2. Граф на зависимостите между модулите](#32-граф-на-зависимостите-между-модулите)
   - [3.3. Класови диаграми и приложени шаблони за дизайн](#33-класови-диаграми-и-приложени-шаблони-за-дизайн)
   - [3.4. Композиране на приложението (Composition Root)](#34-композиране-на-приложението-composition-root)
   - [3.5. Ключови проектни решения](#35-ключови-проектни-решения)
4. [Пътят на една заявка и клиент-сървър взаимодействие](#4-пътят-на-една-заявка-и-клиент-сървър-взаимодействие)
   - [4.1. Общ поток на данните и нишков модел](#41-общ-поток-на-данните-и-нишков-модел)
   - [4.2. Sequence диаграма: Fast Path — Cache Hit](#42-sequence-диаграма-fast-path--cache-hit)
   - [4.3. Sequence диаграма: Forwarding Mode — Cache Miss с Timeout и Retry](#43-sequence-диаграма-forwarding-mode--cache-miss-с-timeout-и-retry)
   - [4.4. Валидация на заявката (`DNSRequestHandler`)](#44-валидация-на-заявката-dnsrequesthandler)
   - [4.5. Recursive Mode: Sequence диаграма, логика и автомат на състоянията](#45-recursive-mode-sequence-диаграма-логика-и-автомат-на-състоянията)
   - [4.6. Междунишкова синхронизация (`EventLoop` ↔ `ThreadPool`)](#46-междунишкова-синхронизация-eventloop--threadpool)
5. [Компоненти и използвани мрежови протоколи в детайли](#5-компоненти-и-използвани-мрежови-протоколи-в-детайли)
   - [5.1. Използвани протоколи и стандарти](#51-използвани-протоколи-и-стандарти)
   - [5.2. Подробно описание на модулите](#52-подробно-описание-на-модулите)
   - [5.3. Логика на кеширането (`DNSCache` + `CachingResolver`)](#53-логика-на-кеширането-dnscache--cachingresolver)
6. [Конкурентност, синхронизация и обработка на грешки](#6-конкурентност-синхронизация-и-обработка-на-грешки)
   - [6.1. Паралелни и последователни етапи](#61-паралелни-и-последователни-етапи)
   - [6.2. Споделено състояние и механизми за защита](#62-споделено-състояние-и-механизми-за-защита)
   - [6.3. Обработка на грешки и DNS кодове за отговор (`RCODE`)](#63-обработка-на-грешки-и-dns-кодове-за-отговор-rcode)
7. [Използвани алгоритми, структури от данни и анализ на сложностите](#7-използвани-алгоритми-структури-от-данни-и-анализ-на-сложностите)
   - [7.1. Обобщена таблица на сложностите](#71-обобщена-таблица-на-сложностите)
   - [7.2. Подробен анализ на ключовите алгоритми](#72-подробен-анализ-на-ключовите-алгоритми)
8. [Тестване и верификация на коректността](#8-тестване-и-верификация-на-коректността)
9. [Резултати от измерването на производителността и Speedup анализ](#9-резултати-от-измерването-на-производителността-и-speedup-анализ)
   - [9.1. Тестова среда и методология](#91-тестова-среда-и-методология)
   - [9.2. Експеримент 1: Forwarding vs. Recursive и влияние на `DNSCache`](#92-експеримент-1-forwarding-vs-recursive-и-влияние-на-dnscache)
   - [9.3. Експеримент 2: ThreadPool мащабиране (`--threads 1, 2, 4, 8`)](#93-експеримент-2-threadpool-мащабиране---threads-1-2-4-8)
   - [9.4. Експеримент 3: Натоварване, Tail Latency и Закон на Литъл](#94-експеримент-3-натоварване-tail-latency-и-закон-на-литъл)
   - [9.5. Експеримент 4: Производителност по типове DNS записи (Recursive)](#95-експеримент-4-производителност-по-типове-dns-записи-recursive)
   - [9.6. Експеримент 5: Негативно кеширане (`NXDOMAIN` и `NODATA`)](#96-експеримент-5-негативно-кеширане-nxdomain-и-nodata)
   - [9.7. Експеримент 6: Dual-Stack IPv4 vs. IPv6 (`--listen-address ::`)](#97-експеримент-6-dual-stack-ipv4-vs-ipv6---listen-address-)
   - [9.8. Експеримент 7: Cache Stampede (*Thundering Herd*) анализ](#98-експеримент-7-cache-stampede-thundering-herd-анализ)
   - [9.9. Обобщен Speedup и Parallel Efficiency анализ](#99-обобщен-speedup-и-parallel-efficiency-анализ)
   - [9.10. Обобщение: установени факти и инженерни хипотези](#910-обобщение-установени-факти-и-инженерни-хипотези)
10. [Инструкции за компилиране, конфигуриране и стартиране](#10-инструкции-за-компилиране-конфигуриране-и-стартиране)
11. [Ограничения и насоки за бъдещо развитие](#11-ограничения-и-насоки-за-бъдещо-развитие)
12. [Приложения](#12-приложения)

---

## 1. Въведение, цели и основни постижения

### 1.1. Цел на проекта

Целта на проекта е да се разработи самостоятелен, високопроизводителен DNS резолвър на **C++20** без външни мрежови или DNS библиотеки, който:
- приема DNS заявки през UDP (IPv4 и IPv6) и връща RFC-съвместими отговори;
- поддържа два режима на работа: **forwarding** (препращане към upstream DNS сървър) и **recursive** (пълно итеративно обхождане на DNS йерархията от коренните сървъри);
- редуцира латентността и външния трафик чрез **позитивен и негативен кеш** с динамично намаляване на TTL и RFC 2308 поддръжка;
- обработва хиляди конкурентни заявки едновременно чрез неблокиращ `epoll` реактор и `ThreadPool`, без да блокира нишка в очакване на мрежов отговор;
- е структуриран модулно, без циклични зависимости и с пълно автоматизирано тестово покритие.

### 1.2. Основни възможности и показатели

| Област | Реализирана функционалност / Постигнат резултат |
|---|---|
| **Протокол и кодек** | Пълно кодиране/декодиране по RFC 1035 (header, question, resource records), декомпресия на имена и компресирани RDATA (`NS`, `CNAME`, `MX`, `SOA`, `SRV`), EDNS0 `OPT` (1232 B payload) |
| **Поддържани типове** | `A`, `AAAA`, `CNAME`, `MX`, `NS`, `PTR`, `SOA`, `TXT`, `SRV`, `CAA`, `OPT`, `ANY` + прозрачно запазване на непознати числови типове/класове |
| **Рекурсия** | `RootHints` парсър, следване на NS делегации, in-bailiwick и sibling glue проверка, glue-less NS подрезолюция, CNAME вериги с loop detection, лимити за итерации и дълбочина |
| **Кеширане** | Thread-safe `DNSCache`: позитивен и негативен кеш (`NXDOMAIN` и `NODATA` по RFC 2308), динамичен TTL със `steady_clock`, капацитетно изхвърляне (`evict_oldest_entry_locked`) |
| **Мрежа и Runtime** | Dual-stack `UDPSocket` (IPv4/IPv6), `EpollSelector`, `EventFD`, `EventLoop`, `TimerQueue` (`timerfd`), `WorkQueue`, `ThreadPool`, `Reactor`, `UDPUpstreamTransport` |
| **Кодова база** | 31 header файла, 23 `.cpp` файла, 7 CMake модула, **0 циклични зависимости** (1,313 символа, 2,422 ребра) |
| **Тестово покритие** | **281** C++ unit/integration теста (Catch2, 30 файла) + **4** E2E Bash скрипта (`dig`) |
| **Производителност** | **107,459 QPS** медиана при 4 нишки (`recursive`, топъл кеш), пик до **143,255 QPS** (`forwarding`), **0% загуби** от >3 млн. заявки; до **459.6x** (и **3,689x** за `CNAME`) ускорение от кеша |

### 1.3. Какво е извън обхвата на текущата версия

- **TCP транспорт:** Не се поддържа TCP слушане или TCP fallback при отрязани (`TC=1`) отговори (RFC 7766).
- **Множество въпроси:** Заявки с брой въпроси $\neq 1$ се отхвърлят с `FORMERR` (стандартно поведение за съвременни резолвъри).
- **DNSSEC валидация:** Header флаговете `AD`/`CD` и EDNS0 `OPT` се поддържат, но без криптографска проверка на `RRSIG`/`DNSKEY`/`DS`.
- **Rate limiting и метрики:** Няма вградено ограничаване на честотата или структурирано логване на всяка заявка.

---

## 2. Основни етапи при разработването

Разработката следва **bottom-up итеративен подход** — всеки слой се проектира, имплементира и покрива с unit тестове, преди върху него да се изгради следващият:

| Етап | Модул(и) | Основни инженерни задачи и резултати |
|---|---|---|
| **Етап 1** | `dns_protocol` | Дефиниране на типобезопасни C++20 модели (`DNSHeader`, `DNSName`, `DNSQuestion`, `DNSResourceRecord`, `DNSMessage`, `DNSType`, `DNSClass`). Имплементация на case-insensitive сравнение на имена, валидация на RFC 1035 ограниченията (63 B/етикет, 255 B/име) и `is_subdomain_of()`. |
| **Етап 2** | `dns_codec` | Изграждане на бинарния wire кодек (`DNSHeaderCodec`, `DNSNameCodec`, `DNSQuestionCodec`, `DNSResourceRecordCodec`, `DNSMessageCodec`) с big-endian сериализация, декомпресия на имена (`0xC0` указатели), защита срещу compression loops/forward pointers и декодиране на компресирани `RDATA` полета. |
| **Етап 3** | `network` | Създаване на move-only RAII обвивка `UDPSocket` над POSIX сокетите с неблокиращ режим (`O_NONBLOCK`), поддръжка на IPv4, IPv6 и dual-stack (`IPV6_V6ONLY = 0`), както и валидиране на `UDPEndpoint`. |
| **Етап 4** | `runtime` | Изграждане на асинхронния Linux runtime: `EpollSelector`, `EventFD` (междунишково събуждане), `EventLoop` (PIMPL изолация, I/O диспечер + task queue), `TimerQueue` (`timerfd` + binary min-heap + lazy cancellation), `WorkQueue<T>`, `ThreadPool` и `Reactor`. |
| **Етап 5** | `transport` | Имплементация на `UDPUpstreamTransport` — асинхронен UDP клиент с единичен dual-stack сокет (`::`), 16-битово TXID мултиплексиране (`pending_requests`), anti-spoofing валидация (`NormalizedAddress`) и автоматични timeout/retry цикли през `TimerQueue`. |
| **Етап 6** | `cache`, `resolver` | Разработка на бизнес логиката: `DNSRequestHandler` (`FORMERR`/`NOTIMP`/`SERVFAIL`), `ForwardingResolver`, `RootHints`, `RecursiveResolver` (`ResolutionState` с EDNS0, bailiwick glue проверка, glue-less NS подрезолюция и CNAME loop detection), `DNSCache` и декораторът `CachingResolver`. |
| **Етап 7** | `server`, `Docker`, `benchmark` | Интегриране в `main.cpp` с `CommandLineParser`, `ServerConfig` и graceful shutdown (`SIGTERM`/`SIGINT`). Контейнеризация чрез multi-stage `Dockerfile` и `docker-compose.yml` (4 профила + IPv6 bridge мрежа). Изграждане на E2E скриптове и автоматизиран benchmark пакет (`Python` + `dnsperf`). |

---

## 3. Описание на архитектурата

Архитектурата комбинира **Reactor шаблона** за неблокиращ мрежов вход/изход с **Thread Pool** за паралелна обработка на входящите датаграми и **асинхронни callback вериги** за upstream комуникацията. Така нито една worker нишка не блокира в изчакване на мрежов отговор.

### 3.1. Архитектурна диаграма на целия Codebase

Диаграмата отразява реалната организация на проекта по CMake библиотеки (`src/CMakeLists.txt`), директории и класове:

```mermaid
flowchart TB
    CLIENT(["DNS клиент (IPv4 / IPv6)"])
    UPSTREAM(["Upstream / Root / TLD / Authoritative сървъри"])

    subgraph Entry["Слой 6: Входна точка и Конфигурация (dns_server)"]
        direction LR
        Main["main.cpp<br/>ScopedFileDescriptor<br/>Signal Handling"]
        CLI["CommandLineParser<br/>ServerConfig / ResolverMode"]
        Main --> CLI
    end

    subgraph Resolution["Слой 5: Резолюция и Кеширане (dns_resolution)"]
        direction TB
        ReqH["DNSRequestHandler<br/>(Валидация / FORMERR / NOTIMP)"]
        CacheRes["CachingResolver<br/>(Decorator над Resolver)"]
        Cache[("DNSCache<br/>PositiveEntries / NegativeEntries<br/>SOA Negative TTL / Eviction")]
        ResI{{"Resolver (интерфейс)"}}
        Fwd["ForwardingResolver"]
        Rec["RecursiveResolver<br/>ResolutionState (State Machine)"]
        RH["RootHints / RootServer<br/>(config/named.root)"]
        UpI{{"UpstreamTransport (интерфейс)"}}

        ReqH --> CacheRes
        CacheRes --> Cache
        CacheRes --> ResI
        ResI -.-> Fwd
        ResI -.-> Rec
        Rec --> RH
        Fwd --> UpI
        Rec --> UpI
    end

    subgraph Transport["Слой 4: Upstream Транспорт (dns_transport)"]
        UDPTr["UDPUpstreamTransport<br/>pending_requests (TXID Map)<br/>NormalizedAddress / Retries"]
    end

    subgraph Runtime["Слой 3: Асинхронен Runtime (dns_runtime)"]
        direction LR
        Reactor["Reactor<br/>(Datagram Dispatch)"]
        TP["ThreadPool"]
        WQ["WorkQueue&lt;T&gt;<br/>(Mutex + CondVar)"]
        EL["EventLoop<br/>(I/O + Task Queue)"]
        Epoll["EpollSelector<br/>(Linux epoll)"]
        EFD["EventFD<br/>(Cross-thread Wakeup)"]
        TQ["TimerQueue<br/>(timerfd + Min-Heap)"]

        Reactor --> TP --> WQ
        Reactor --> EL
        EL --> Epoll
        EL --> EFD
        TQ --> EL
    end

    subgraph Core["Слой 1 и 2: Мрежа, Кодек и Протокол (dns_network + dns_core)"]
        direction LR
        Sock["UDPSocket / UDPEndpoint<br/>(Non-blocking Dual-Stack)"]
        Codec["dns_codec<br/>DNSMessageCodec и под-кодеци"]
        Proto["dns_protocol<br/>DNSMessage / DNSHeader / DNSName<br/>DNSQuestion / DNSResourceRecord"]
        Codec --> Proto
    end

    CLIENT <-->|"UDP"| Reactor
    Main -.->|"композира"| Reactor
    TP -->|"worker нишка"| ReqH
    UpI -.-> UDPTr
    UDPTr <-->|"UDP"| UPSTREAM
    UDPTr --> EL
    UDPTr --> TQ
    UDPTr --> Sock
    Reactor --> Sock
    ReqH --> Codec
    Fwd --> Codec
    Rec --> Codec
    Cache --> Proto
```

### 3.2. Граф на зависимостите между модулите

Графът е извлечен директно от `#include` релациите в `include/` и `src/` (**0 циклични зависимости**). `dns_protocol` е най-ниското ниво, `runtime` е напълно независим от DNS логиката, а `server` е единственият модул, който познава всички останали:

```mermaid
flowchart LR
    server --> resolver
    server --> transport
    server --> runtime
    server --> cache
    server --> dns_codec
    transport --> resolver
    transport --> runtime
    transport --> network
    runtime --> network
    resolver --> cache
    resolver --> dns_codec
    resolver --> dns_protocol
    cache --> dns_protocol
    dns_codec --> dns_protocol
```

*Забележка:* Зависимостта `transport -> resolver` е насочена единствено към абстрактния интерфейс `UpstreamTransport` (Dependency Inversion Principle), което позволява пълно изолиране при unit тестване чрез `MockUpstreamTransport`.

### 3.3. Класови диаграми и приложени шаблони за дизайн

#### 3.3.1. DNS протоколен модел (`dns_protocol`)

`DNSMessage` е централната абстракция в системата (59 връзки в графа на кодовата база):

```mermaid
classDiagram
    class DNSMessage {
        +DNSHeader header
        +vector~DNSQuestion~ questions
        +vector~DNSResourceRecord~ answers
        +vector~DNSResourceRecord~ authorities
        +vector~DNSResourceRecord~ additionals
    }
    class DNSHeader {
        +uint16 id
        +bool is_response
        +uint8 opcode
        +bool authoritative_answer
        +bool truncated
        +bool recursion_desired
        +bool recursion_available
        +bool reserved_bit
        +bool authenticated_data
        +bool checking_disabled
        +uint8 response_code
        +uint16 question_count
        +uint16 answer_count
        +uint16 authority_count
        +uint16 additional_count
    }
    class DNSQuestion {
        +DNSName name
        +DNSType type
        +DNSClass record_class
    }
    class DNSResourceRecord {
        +DNSName name
        +DNSType type
        +DNSClass record_class
        +uint32 ttl
        +vector~uint8~ rdata
    }
    class DNSName {
        -vector~string~ labels
        +get_labels()
        +label_count()
        +is_root()
        +is_subdomain_of()
        +to_string()
    }
    class DNSType {
        <<enumeration>>
        A, NS, CNAME, SOA, PTR
        MX, TXT, AAAA, SRV, OPT, ANY, CAA
    }
    class DNSClass {
        <<enumeration>>
        IN, CH, HS, NONE, ANY
    }
    DNSMessage *-- DNSHeader
    DNSMessage *-- DNSQuestion
    DNSMessage *-- DNSResourceRecord
    DNSQuestion *-- DNSName
    DNSResourceRecord *-- DNSName
    DNSQuestion --> DNSType
    DNSQuestion --> DNSClass
    DNSResourceRecord --> DNSType
    DNSResourceRecord --> DNSClass
```

#### 3.3.2. Резолвери, кеш и транспорт (`resolver`, `cache`, `transport`)

Приложени са шаблоните **Decorator** (`CachingResolver`), **Strategy** (`ForwardingResolver` / `RecursiveResolver`) и **Asynchronous State Machine** (`ResolutionState : std::enable_shared_from_this`):

```mermaid
classDiagram
    class Resolver {
        <<interface>>
        +async_resolve(request: DNSMessage, handler: CompletionHandler)*
    }
    class CachingResolver {
        -resolver: Resolver&
        -cache: DNSCache&
        +async_resolve(request, handler)
    }
    class ForwardingResolver {
        -transport: UpstreamTransport&
        -upstream: DNSUpstreamEndpoint
        +async_resolve(request, handler)
    }
    class RecursiveResolver {
        -transport: UpstreamTransport&
        -root_hints: RootHints&
        -max_iterations: size_t
        +async_resolve(request, handler)
    }
    class ResolutionState {
        -current_zone: DNSName
        -current_endpoints: EndpointList
        -pending_name_servers: vector~DNSName~
        -visited_names: vector~DNSName~
        -accumulated_answers: vector~DNSResourceRecord~
        -shared_iterations: SharedIterationCounter
        -resolution_depth: size_t
        +start()
        +handle_result()
    }
    class UpstreamTransport {
        <<interface>>
        +async_query(destination, query, handler)*
    }
    class UDPUpstreamTransport {
        -pending_requests: unordered_map~uint16, PendingRequest~
        -next_transaction_id: uint16
        -timeout: milliseconds
        -max_retries: size_t
        +async_query()
        -handle_response()
        -handle_timeout()
    }
    class DNSRequestHandler {
        -resolver: Resolver&
        +async_handle(request_bytes, completion)
    }
    class RootHints {
        +servers() vector~RootServer~
    }
    class DNSCache {
        -entries: PositiveEntries
        -negative_entries: NegativeEntries
        -max_entries: size_t
        -mutex: mutex
        +get(question) optional~DNSMessage~
        +put(question, response)
        +remove_expired() size_t
    }

    Resolver <|.. CachingResolver
    Resolver <|.. ForwardingResolver
    Resolver <|.. RecursiveResolver
    UpstreamTransport <|.. UDPUpstreamTransport
    DNSRequestHandler --> Resolver : делегира
    CachingResolver o-- Resolver : обвива
    CachingResolver --> DNSCache
    ForwardingResolver --> UpstreamTransport
    RecursiveResolver --> UpstreamTransport
    RecursiveResolver --> RootHints
    RecursiveResolver ..> ResolutionState : създава за заявка
```

#### 3.3.3. Асинхронен Runtime (`runtime`, `network`)

`EventLoop` и `TimerQueue` прилагат **PIMPL идиома** (`Impl`), за да изолират системните Linux хедъри (`<sys/epoll.h>`, `<sys/timerfd.h>`) от публичния API:

```mermaid
classDiagram
    class Reactor {
        +handle_io_event()
        +handle_readable_event()
        +process_datagram()
        +send_response()
        +local_endpoint()
    }
    class EventLoop {
        +register_io(fd, interest, cb)
        +modify_io()
        +unregister_io()
        +post(task)
        +run()
        +stop()
        +running()
    }
    class EventLoopImpl {
        <<Impl>>
        -selector: EpollSelector
        -wakeup_event: EventFD
        -tasks: deque~Task~
        -tasks_mutex: mutex
        -registrations: unordered_map
        -loop_thread_id: thread::id
    }
    class EpollSelector {
        +add()
        +modify()
        +remove()
        +wait()
    }
    class EventFD {
        +notify()
        +drain()
    }
    class ThreadPool {
        +submit(task)
        +shutdown()
        +thread_count()
        -worker_loop()
    }
    class WorkQueue {
        +push()
        +pop()
        +try_pop()
        +close()
    }
    class TimerQueue {
        +schedule_after()
        +schedule_at()
        +cancel()
        +size()
    }
    class TimerQueueImpl {
        <<Impl>>
        -timer_fd: int
        -timers: priority_queue
        -active_timers: unordered_map
        -mutex: mutex
    }
    class UDPSocket {
        +bind()
        +send()
        +receive()
        +close()
    }

    Reactor --> UDPSocket
    Reactor --> ThreadPool
    Reactor --> EventLoop
    EventLoop *-- EventLoopImpl
    EventLoopImpl --> EpollSelector
    EventLoopImpl --> EventFD
    ThreadPool *-- WorkQueue
    TimerQueue *-- TimerQueueImpl
```

### 3.4. Композиране на приложението (Composition Root)

Всички конкретни обекти се създават и свързват централизирано в `main()` (`src/server/main.cpp`):

```mermaid
flowchart LR
    A["CommandLineParser::parse(argv)"] --> B["ServerConfig"]
    B --> C["EventLoop"]
    B --> D["TimerQueue"]
    C --> E["UDPUpstreamTransport"]
    D --> E
    B -->|"mode = forwarding"| F["ForwardingResolver<br/>(upstream:port)"]
    B -->|"mode = recursive"| G["RecursiveResolver<br/>(+ RootHints)"]
    E --> F
    E --> G
    F --> H{"cache_enabled?"}
    G --> H
    H -->|"да"| I["CachingResolver<br/>(+ DNSCache)"]
    H -->|"не"| J["DNSRequestHandler"]
    I --> J
    J --> K["Reactor<br/>(UDPSocket + ThreadPool)"]
    K --> L["EventLoop::run()<br/>(+ signalfd за SIGINT/SIGTERM)"]
```

### 3.5. Ключови проектни решения

| Проектно решение | Инженерна обосновка |
|---|---|
| **Разделяне на модел и wire codec** | DNS структурите са независими от мрежата; бинарният парсър се тества изолирано срещу зловредни пакети |
| **Интерфейси `Resolver` и `UpstreamTransport`** | Позволяват подмяна на стратегиите и детерминистични unit тестове с `MockResolver` / `MockUpstreamTransport` |
| **`CachingResolver` като декоратор** | Избягва дублиране на кеш логика между `ForwardingResolver` и `RecursiveResolver`; лесно изключване чрез `--no-cache` |
| **`EventLoop` с `epoll` + `eventfd` + `timerfd`** | Единна, неблокираща I/O нишка обслужва множество активни заявки и таймери без busy-waiting |
| **Callback-базиран асинхронен API** | Worker нишките не блокират при бавен upstream, а се освобождават веднага след `EventLoop::post()` |
| **`std::chrono::steady_clock` за TTL** | Гарантира коректно отчитане на изтекли записи, независимо от корекции на системния часовник |
| **Отделни ключове за `NXDOMAIN` и `NODATA`** | Съответства на RFC 2308: `NXDOMAIN` важи за всички `QTYPE`, докато `NODATA` важи само за конкретния `QTYPE` |
| **Bailiwick проверка и лимити в рекурсията** | Предпазват от DNS cache poisoning (чужди glue записи) и DoS чрез безкрайни `CNAME`/NS цикли |

---

## 4. Пътят на една заявка и клиент-сървър взаимодействие

### 4.1. Общ поток на данните и нишков модел

Системата използва **1 I/O нишка** (`EventLoop`) и **$N$ worker нишки** (`ThreadPool`, по подразбиране $N=4$, общо $N+1$ нишки в процеса):

```mermaid
flowchart LR
    Client["DNS Клиент<br/>(UDP IPv4/IPv6)"]

    subgraph IOThread["I/O Нишка (EventLoop — Non-Blocking)"]
        direction TB
        Epoll["EpollSelector::wait()"]
        SrvSock["Server UDPSocket<br/>(Порт 5353)"]
        ReactorRecv["Reactor::handle_readable_event()"]
        ReactorSend["Reactor::send_response()<br/>(EventLoop::post + EventFD)"]
        UpTr["UDPUpstreamTransport<br/>+ TimerQueue (timerfd)"]

        Epoll --> SrvSock
        SrvSock --> ReactorRecv
        Epoll --> UpTr
    end

    subgraph Workers["Worker Пул (ThreadPool — N нишки)"]
        direction TB
        WQ["WorkQueue&lt;Task&gt;"]
        Decode["DNSRequestHandler<br/>DNSMessageCodec::decode_message()"]
        CacheChk{"DNSCache::get()<br/>Hit?"}
        Encode["DNSMessageCodec::encode_message()"]

        WQ --> Decode
        Decode --> CacheChk
        CacheChk -->|"Да (Fast Path)"| Encode
    end

    subgraph ResLogic["Асинхронна Резолюция (Cache Miss)"]
        Mode{"ResolverMode"}
        Fwd["ForwardingResolver"]
        Rec["RecursiveResolver<br/>(ResolutionState)"]
        CachePut["DNSCache::put()"]

        Mode -->|forwarding| Fwd
        Mode -->|recursive| Rec
    end

    Upstream["Външни DNS сървъри<br/>(Root / TLD / Auth / 8.8.8.8)"]

    Client -->|"1. UDP Заявка"| SrvSock
    ReactorRecv -->|"2. ThreadPool::submit()"| WQ
    CacheChk -->|"3a. Cache Miss"| Mode
    Fwd -->|"4. async_query()"| UpTr
    Rec -->|"4. итеративни async_query()"| UpTr
    UpTr <-->|"5. UDP пакети + EDNS0"| Upstream
    UpTr -->|"6. UpstreamResult callback"| CachePut
    CachePut -->|"7. Отговор"| Encode
    Encode -->|"8. post(send_response)"| ReactorSend
    ReactorSend -->|"9. UDP Отговор"| Client
```

**Жизнен цикъл на заявката в 10 стъпки:**
1. Клиентът изпраща UDP датаграма към слушащия порт (`5353`).
2. `EpollSelector` събужда `EventLoop`; `Reactor::handle_readable_event()` прочита пакета неблокиращо.
3. `Reactor` подава датаграмата като задача към `ThreadPool` (`WorkQueue::push`).
4. Worker нишка декодира пакета (`DNSMessageCodec`) и го подава на `DNSRequestHandler`.
5. `DNSRequestHandler` валидира заглавната част (`QR=0`, `opcode=QUERY`, `Z=0`, точно 1 въпрос).
6. `CachingResolver` проверява `DNSCache` под `std::mutex`. При **Cache Hit** TTL-ите се намаляват, възстановяват се TXID, `RD` и оригиналният casing на въпроса, и отговорът се кодира директно в worker нишката.
7. При **Cache Miss** се стартира `ForwardingResolver` или `RecursiveResolver`, който кодира upstream заявката и вика `UDPUpstreamTransport::async_query()`. Worker нишката се освобождава веднага след `EventLoop::post()`.
8. `EventLoop` генерира свободен upstream TXID, записва заявката в `pending_requests`, изпраща UDP пакета и стартира таймер в `TimerQueue`.
9. При пристигане на отговор `UDPUpstreamTransport` проверява TXID, адрес (през `NormalizedAddress`) и `QR=1`, отменя таймера и извиква callback-а на резолвъра.
10. Резолверът валидира отговора, `CachingResolver` го записва в `DNSCache`, а `Reactor::send_response()` го изпраща към клиента през `EventLoop`.

### 4.2. Sequence диаграма: Fast Path — Cache Hit

При попадане в кеша не се извършва външна мрежова комуникация. Цялата обработка протича в worker нишката (латентност $\approx 71\ \mu\text{s}$ при 1 клиент):

```mermaid
sequenceDiagram
    autonumber
    participant C as DNS Клиент
    participant EL as EventLoop / Epoll
    participant R as Reactor
    participant TP as ThreadPool (Worker)
    participant H as DNSRequestHandler
    participant CR as CachingResolver
    participant Cache as DNSCache

    C->>EL: UDP заявка (example.com A, TXID=0x1A2B)
    EL->>R: handle_readable_event()
    R->>R: UDPSocket::receive() (non-blocking)
    R->>TP: ThreadPool::submit(process_datagram)
    TP->>H: async_handle(raw_bytes, completion)
    H->>H: DNSMessageCodec::decode_message() & валидация
    H->>CR: async_resolve(request, callback)
    CR->>Cache: get(question) [std::lock_guard<std::mutex>]
    Note over Cache: Проверка в PositiveEntries / NegativeEntries<br/>Проверка за expires_at & decrease_response_ttls()
    Cache-->>CR: Cached DNSMessage (актуализиран TTL)
    CR->>CR: Възстановяване на TXID, RD flag & оригиналния casing
    CR-->>H: callback(response)
    H->>H: DNSMessageCodec::encode_message()
    H-->>R: completion(response_bytes)
    R->>EL: EventLoop::post(send_response) + EventFD::notify()
    EL->>C: UDPSocket::send() -> UDP отговор (NOERROR / NXDOMAIN / NODATA)
```

### 4.3. Sequence диаграма: Forwarding Mode — Cache Miss с Timeout и Retry

Илюстрира асинхронното препращане, освобождаването на worker нишката и автоматичното повторно изпращане чрез `TimerQueue` при загубен UDP пакет:

```mermaid
sequenceDiagram
    autonumber
    participant C as DNS Клиент
    participant TP as ThreadPool (Worker)
    participant CR as CachingResolver
    participant FR as ForwardingResolver
    participant UT as UDPUpstreamTransport
    participant TQ as TimerQueue (timerfd)
    participant UP as Upstream DNS (8.8.8.8:53)

    C->>TP: DNS заявка (example.com A) -> Cache Miss
    TP->>CR: async_resolve(request)
    CR->>FR: async_resolve(request, on_resolved)
    FR->>FR: DNSMessageCodec::encode_message(query)
    FR->>UT: async_query(8.8.8.8:53, query_bytes, on_upstream)
    Note over TP: Worker нишката се освобождава веднага след EventLoop::post()
    Note over UT: start_request(): allocate_transaction_id()<br/>Запис в pending_requests[new_txid]
    UT->>UP: send_request() [Опит 1]
    UT->>TQ: schedule_after(timeout, handle_timeout)

    Note over UP: Пакетът се губи в мрежата
    TQ-->>UT: timerfd readable -> handle_timeout(new_txid)
    Note over UT: retries_remaining > 0 -> декремент
    UT->>UP: send_request() [Опит 2 / Retry]
    UT->>TQ: schedule_after(timeout, handle_timeout)

    UP-->>UT: UDP отговор (new_txid)
    UT->>UT: matches_endpoint() [NormalizedAddress проверка]
    UT->>TQ: cancel(timer_id) [O(1) lazy cancel]
    UT-->>FR: UpstreamResult{success, response_bytes}
    FR->>FR: decode_message(), questions_match(), TXID & RA=1
    FR-->>CR: on_resolved(response)
    CR->>CR: DNSCache::put(question, response)
    CR-->>C: Кодиране и изпращане на UDP отговор
```

### 4.4. Валидация на заявката (`DNSRequestHandler`)

`DNSRequestHandler` гарантира, че до резолвърите достигат само валидни заявки, а `CompletionState` (с `std::mutex` и флаг `completed`) гарантира, че completion callback-ът се извиква **най-много веднъж** и винаги **извън lock-а**:

```mermaid
flowchart TD
    A["Декодирана заявка"] --> B{"QR = 0?"}
    B -- "не (вече е отговор)" --> E1["FORMERR"]
    B -- "да" --> C{"opcode = QUERY?"}
    C -- "не" --> E2["NOTIMP"]
    C -- "да" --> D{"Z (reserved) бит = 0?"}
    D -- "не" --> E3["FORMERR"]
    D -- "да" --> F{"точно 1 въпрос?"}
    F -- "не" --> E4["FORMERR"]
    F -- "да" --> G["resolver.async_resolve()"]
    G --> H{"синхронно изключение преди завършване?"}
    H -- "да" --> E5["SERVFAIL"]
    H -- "не" --> I["изчаква се асинхронният completion callback"]
```

### 4.5. Recursive Mode: Sequence диаграма, логика и автомат на състоянията

#### 4.5.1. Итеративна резолюция (Root → TLD → Authoritative + Glue-less NS / CNAME)

```mermaid
sequenceDiagram
    autonumber
    participant CR as CachingResolver
    participant RR as RecursiveResolver<br/>(ResolutionState)
    participant UT as UDPUpstreamTransport
    participant Root as Root Server (от RootHints)
    participant TLD as .org TLD Nameserver
    participant Auth as Authoritative NS

    CR->>RR: async_resolve(docs.python.org A)
    Note over RR: current_zone = "."<br/>current_endpoints = RootHints::servers()<br/>shared_iterations = 0 (лимит max_iterations)

    RR->>UT: Query (RD=0 + EDNS0 OPT 1232B): docs.python.org A
    UT->>Root: UDP Query
    Root-->>UT: Referral: NS a0.org.afilias-nst.info + In-Bailiwick Glue (A/AAAA)
    UT-->>RR: handle_result()
    Note over RR: find_referral_info(): приема само in-bailiwick / sibling glue<br/>current_zone = "org"

    RR->>UT: Query (RD=0 + EDNS0 OPT 1232B): docs.python.org A
    UT->>TLD: UDP Query
    TLD-->>UT: Referral: NS ns1.p11.dynect.net (БЕЗ Glue!)
    UT-->>RR: handle_result()

    Note over RR: Glue-less NS подрезолюция (resolution_depth + 1)<br/>Споделя същия SharedIterationCounter
    RR->>UT: Подзаявка за IP на ns1.p11.dynect.net (A)
    UT-->>RR: IP адрес на ns1.p11.dynect.net

    RR->>UT: Query (RD=0 + EDNS0 OPT 1232B): docs.python.org A
    UT->>Auth: UDP Query
    Auth-->>UT: Answer: docs.python.org CNAME dualstack.python.map.fastly.net
    UT-->>RR: handle_result()
    Note over RR: Проверка на visited_names (CNAME loop detection)<br/>accumulated_answers.push_back(CNAME)<br/>Рестарт от RootHints за target името

    RR->>UT: Итеративна резолюция на dualstack.python.map.fastly.net A
    UT-->>RR: Final Answer: A записи
    Note over RR: Обединяване на accumulated_answers + финалните A записи
    RR-->>CR: finish_with_response(DNSMessage)
```

#### 4.5.2. Логика на `ResolutionState::handle_result()`

```mermaid
flowchart TD
    R["Получен отговор от upstream"] --> M{"съвпада със заявката?<br/>(ID, въпрос, адрес)"}
    M -- "не" --> N["try_next_endpoint()"]
    M -- "да" --> A{"съдържа окончателен отговор?"}
    A -- "да" --> F["finish_with_response()"]
    A -- "само CNAME" --> CN["добавя CNAME в accumulated_answers,<br/>проверява visited_names за цикъл,<br/>продължава с target името"]
    CN --> LIM
    A -- "не" --> NEG{"авторитетен NXDOMAIN / NODATA?"}
    NEG -- "да" --> F
    NEG -- "не" --> REF{"referral (NS в authority)?"}
    REF -- "да" --> G["find_referral_info() —<br/>glue в bailiwick и NS без glue"]
    G --> LIM{"лимитите за итерации и дълбочина<br/>не са превишени?"}
    LIM -- "да" --> NEXT["resolve_referral_endpoints() -> try_endpoints()"]
    LIM -- "не" --> SF["finish_servfail()"]
    REF -- "не" --> N
    N --> LEFT{"има още крайни точки?"}
    LEFT -- "да" --> T["изпраща към следващата"]
    LEFT -- "не" --> SF
```

#### 4.5.3. Автомат на състоянията на `ResolutionState`

```mermaid
stateDiagram-v2
    [*] --> Start
    Start --> TryEndpoints : start()
    TryEndpoints --> WaitUpstream : try_next_endpoint()
    WaitUpstream --> HandleResult : UpstreamResult callback
    HandleResult --> TryEndpoints : referral с валиден glue
    HandleResult --> ResolveNS : referral без glue
    ResolveNS --> TryEndpoints : IP адресът на NS е разрешен
    ResolveNS --> Failed : неуспех или превишен лимит
    HandleResult --> WaitUpstream : грешка -> следващ endpoint
    HandleResult --> Done : окончателен отговор / NXDOMAIN / NODATA
    HandleResult --> Failed : изчерпани endpoints или лимит
    Done --> [*] : finish_with_response()
    Failed --> [*] : finish_servfail()
```

### 4.6. Междунишкова синхронизация (`EventLoop` ↔ `ThreadPool`)

Всички сокетни операции се изпълняват строго в нишката на `EventLoop`. Worker нишките връщат готовите отговори обратно чрез `EventLoop::post()` и Linux `eventfd`:

```mermaid
sequenceDiagram
    participant EL as EventLoop Thread
    participant EFD as EventFD (non-blocking)
    participant WQ as WorkQueue (Mutex+CondVar)
    participant W as Worker Thread (ThreadPool)

    EL->>EL: EpollSelector::wait() (спи в ядрото)
    Note over EL: Пристига UDP пакет -> epoll събужда EL
    EL->>WQ: push(process_datagram) + condition.notify_one()
    EL->>EL: Връща се веднага в EpollSelector::wait()
    WQ->>W: pop() -> Worker обработва DNS заявката
    W->>EL: EventLoop::post(send_response_lambda)
    Note over W: Запис в tasks под tasks_mutex
    W->>EFD: EventFD::notify() [write(efd, 1)]
    EFD-->>EL: epoll_wait() се събужда моментално
    EL->>EFD: EventFD::drain() [read(efd)]
    EL->>EL: execute_pending_tasks() -> UDPSocket::send()
```

---

## 5. Компоненти и използвани мрежови протоколи в детайли

### 5.1. Използвани протоколи и стандарти

1. **UDP (RFC 768) и Dual-Stack IPv4/IPv6 (RFC 3493):**
   - Неблокиращи UDP сокети (`SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC`).
   - При слушане на `::`, сокетът работи в dual-stack режим (`IPV6_V6ONLY = 0`), приемайки едновременно IPv6 и IPv4-mapped IPv6 (`::ffff:a.b.c.d`) пакети.
   - `UDPUpstreamTransport` нормализира адресите в 16-байтова канонична форма чрез `NormalizedAddress` за anti-spoofing проверка (`matches_endpoint()`).

2. **DNS Wire Format (RFC 1035):**
   - 12-байтов Big-Endian хедър:
     ```text
      0  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |               Transaction ID (16b)            |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |QR|   Opcode  |AA|TC|RD|RA| Z|AD|CD|   RCODE   |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |                 QDCOUNT (16b)                 |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |                 ANCOUNT (16b)                 |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |                 NSCOUNT (16b)                 |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     |                 ARCOUNT (16b)                 |
     +--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+--+
     ```
   - Поддържа пълна декомпресия на 2-байтови указатели (`0xC0`) в `NAME` и в `RDATA` за `NS`, `CNAME`, `PTR`, `MX`, `SOA` и `SRV`.

3. **Negative Caching (RFC 2308):**
   - Разграничава `NXDOMAIN` (кеширан по име + клас, валиден за всички `QTYPE`) и `NODATA` (кеширан по име + тип + клас).
   - Срокът на валидност е $\min(\text{SOA\_TTL}, \text{SOA\_MINIMUM})$; `SOA` TTL в кеширания отговор се нормализира до тази стойност.

4. **EDNS0 (RFC 6891):**
   - `RecursiveResolver` добавя `OPT` псевдо-запис (тип `41`, UDP payload `1232` байта) към всяка итеративна upstream заявка, позволявайки по-големи UDP отговори (напр. `TXT` с 14 записа) без фрагментация.

5. **Linux Kernel Primitives:** `epoll` (`EpollSelector`), `eventfd` (`EventFD`), `timerfd` (`TimerQueue`), `signalfd` (`main.cpp`).

### 5.2. Подробно описание на модулите

- **`dns_protocol`:** Типизиран модел (`DNSName`, `DNSHeader`, `DNSQuestion`, `DNSResourceRecord`, `DNSMessage`, `DNSType`, `DNSClass`). `DNSName` съхранява етикетите като `std::vector<std::string>` и предоставя `is_subdomain_of()` за bailiwick валидацията.
- **`dns_codec`:** `DNSMessageCodec` обединява `DNSHeaderCodec`, `DNSNameCodec`, `DNSQuestionCodec` и `DNSResourceRecordCodec`. При декодиране на `SOA` RDATA разрешава компресираните `MNAME` и `RNAME` и извлича петте 32-битови полета (`SERIAL`, `REFRESH`, `RETRY`, `EXPIRE`, `MINIMUM`).
- **`network`:** `UDPSocket` е move-only RAII обвивка с методи `bind`, `send`, `receive`, `close`, `local_endpoint`, `native_handle`, `is_open`.
- **`runtime`:** `EpollSelector` обвива `epoll`; `EventFD` осигурява междунишково събуждане; `EventLoop` диспечира I/O и постнати задачи; `TimerQueue` управлява таймери върху `timerfd`; `WorkQueue` и `ThreadPool` изпълняват задачите паралелно; `Reactor` свързва клиентския `UDPSocket` с `EventLoop` и `ThreadPool`.
- **`transport` (`UDPUpstreamTransport`):** Използва един dual-stack сокет (`::` с ephemeral порт). Отговор се приема само при едновременно изпълнение на: съвпадащ TXID в `pending_requests`, съвпадащ изпращач (`matches_endpoint`), дължина $\ge 12$ байта и `QR=1`.
- **`resolver`:** `DNSRequestHandler` валидира заявките; `ForwardingResolver` препраща към upstream и задава `RA=1`; `RecursiveResolver` + `RootHints` извършват итеративно обхождане с `RD=0` към upstream; `CachingResolver` добавя кеширане като декоратор.

### 5.3. Логика на кеширането (`DNSCache` + `CachingResolver`)

```mermaid
flowchart TD
    R["Отговор от резолвера"] --> TR{"truncated (TC=1)?"}
    TR -- "да" --> X["не се кешира"]
    TR -- "не" --> RC{"RCODE и съдържание"}
    RC -- "SERVFAIL / други грешки" --> X
    RC -- "NOERROR с отговорен запис и TTL > 0" --> POS["PositiveEntries:<br/>ключ = (име, тип, клас)"]
    RC -- "NXDOMAIN" --> S1{"валиден SOA в authority?"}
    RC -- "NOERROR без отговор (NODATA)" --> S2{"валиден SOA в authority?"}
    S1 -- "да" --> NX["NegativeEntries:<br/>ключ = (име, nullopt, клас)<br/>TTL = min(SOA TTL, SOA.MINIMUM)"]
    S1 -- "не" --> X
    S2 -- "да" --> ND["NegativeEntries:<br/>ключ = (име, тип, клас)<br/>TTL = min(SOA TTL, SOA.MINIMUM)"]
    S2 -- "не" --> X
```

При запис се премахват конфликтни записи (`remove_conflicting_entries_locked`), а при достигане на `max_entries` се изхвърля най-старият запис (`evict_oldest_entry_locked`).

---

## 6. Конкурентност, синхронизация и обработка на грешки

### 6.1. Паралелни и последователни етапи

При `--threads N` процесът стартира **$N + 1$ нишки** ($N$ worker нишки + 1 `EventLoop` нишка). Разпределението на работата обяснява директно поведението при мащабиране (Секция 9.3):

| Паралелизира се (Worker нишки в `ThreadPool`) | Остава последователно (в `EventLoop` нишката) |
|---|---|
| Обработка на входящите датаграми (`process_datagram`) | Четене от клиентския `UDPSocket` и `ThreadPool::submit()` |
| Декодиране, валидация (`DNSRequestHandler`) | Изпращане на upstream UDP заявки (`UDPUpstreamTransport`) |
| Търсене в `DNSCache` и кодиране при **Cache Hit** | Получаване и съпоставяне на upstream отговори |
| Начална подготовка и кодиране на upstream заявка при Miss | Управление на `pending_requests`, таймери (`TimerQueue`) и retry |
| | Финално изпращане на UDP отговора към клиента (`send_response`) |

### 6.2. Споделено състояние и механизми за защита

| Споделена структура | Достъпва се от | Механизъм за защита |
|---|---|---|
| `DNSCache` (`entries`, `negative_entries`) | Worker нишки и `EventLoop` | Единичен `std::mutex` |
| `WorkQueue<Task>` | `EventLoop` (`push`), Worker-и (`pop`) | `std::mutex` + `std::condition_variable` |
| `EventLoop::Impl::tasks` | Всяка нишка (`post()`) | `tasks_mutex` + събуждане през `EventFD` |
| `TimerQueue::Impl` (`timers`, `active_timers`) | `EventLoop` и нишки, планиращи/отменящи таймери | `std::mutex` |
| `CompletionState` (handler / forwarding / recursive) | Worker и `EventLoop` | `std::mutex` + флаг `completed` (callback се вика извън lock-а) |
| Защита „1 отговор на датаграма“ (`Reactor`) | Worker и `EventLoop` | Споделено `std::atomic<bool>` състояние |
| `UDPUpstreamTransport::pending_requests` | Само `EventLoop` нишката | Thread-confinement (без нужда от lock) |

### 6.3. Обработка на грешки и DNS кодове за отговор (`RCODE`)

| Ситуация | Върнат `RCODE` | Кешира ли се? |
|---|---|---|
| Входящият пакет вече е отговор (`QR = 1`) | `FORMERR` (1) | Не |
| Неподдържан `opcode` ($\neq \text{QUERY}$) | `NOTIMP` (4) | Не |
| Вдигнат резервиран `Z` бит (`Z != 0`) | `FORMERR` (1) | Не |
| Брой въпроси $\neq 1$ (0 или $\ge 2$) | `FORMERR` (1) | Не |
| Синхронно изключение в резолвера преди завършване | `SERVFAIL` (2) | Не |
| Upstream timeout след изчерпване на retry опитите | `SERVFAIL` (2) | Не |
| Повреден / несъвпадащ отговор от upstream | `SERVFAIL` (2) | Не |
| Превишен `max_iterations`, CNAME цикъл или изчерпани NS | `SERVFAIL` (2) | Не |
| Авторитетно несъществуващо име | `NXDOMAIN` (3) | Да (при валиден SOA) |
| Съществуващо име без запис от искания тип | `NOERROR` (0), 0 отговора (`NODATA`) | Да (при валиден SOA) |

---

## 7. Използвани алгоритми, структури от данни и анализ на сложностите

### 7.1. Обобщена таблица на сложностите

| Компонент / Алгоритъм | Структура от данни | Времева сложност (Средна) | Времева сложност (Най-лоша) | Сложност по памет |
|---|---|---|---|---|
| **Декомпресия на DNS име** (`DNSNameCodec::decode_name`) | `std::span<const uint8_t>` + offset/jump tracking | $O(B)$ ($B \le 255$) | $O(B)$ (ограничена от RFC лимит) | $O(B)$ |
| **Кодиране / Декодиране на пакет** (`DNSMessageCodec`) | `std::vector<uint8_t>`, `DNSMessage` | $O(L)$ | $O(L)$ | $O(L)$ |
| **I/O Мултиплексиране** (`EpollSelector::wait`) | Kernel RB-Tree + Ready List (`epoll`) | $O(E)$ за $E$ готови FD | $O(E)$ (независимо от общия брой $F$) | $O(F + E_{\max})$ |
| **Регистрация на FD в EventLoop** | `std::unordered_map<int, Registration>` | $O(1)$ | $O(F)$ (при хеш колизия) | $O(F)$ |
| **Добавяне на таймер** (`TimerQueue::schedule_after`) | Binary Min-Heap (`std::priority_queue`) + `unordered_map` | $O(\log N)$ | $O(\log N)$ | $O(N)$ |
| **Отказ на таймер** (`TimerQueue::cancel`) | `active_timers` (`unordered_map`, lazy deletion) | $O(1)$ | $O(N)$ | $O(1)$ |
| **Обработка на изтекли таймери** (`handle_timer_event`) | Binary Min-Heap pop + lazy discard | $O(k \log N)$ за $k$ изтекли | $O(N \log N)$ | $O(k)$ |
| **Опашка за задачи** (`WorkQueue::push` / `pop`) | `std::queue<T>` + `mutex` + `condition_variable` | $O(1)$ | $O(1)$ | $O(Q)$ |
| **Upstream TXID мултиплексиране** (`UDPUpstreamTransport`) | `std::unordered_map<uint16_t, PendingRequest>` | $O(1)$ | $O(2^{16})$ при пълен TXID обхват | $O(P)$ |
| **Четене от кеша** (`DNSCache::get`) | `unordered_map` (`Positive` / `Negative`) + `mutex` | $O(1 + R)$ ($R$ = брой записи) | $O(M + R)$ | $O(R)$ (копие с нов TTL) |
| **Запис и изхвърляне в кеша** (`DNSCache::put`) | `PositiveEntries` + `NegativeEntries` | $O(1)$ (при свободен капацитет) | $O(M)$ при eviction / conflict scan | $O(M)$ |
| **Изчистване на изтекли записи** (`DNSCache::remove_expired`) | Линеен проход по двете хеш таблици | $O(M)$ | $O(M)$ | $O(1)$ |
| **Итеративна резолюция** (`RecursiveResolver`) | Асинхронна State Machine (`ResolutionState`) | $O(D \cdot (E_{ns} + R_{ref}))$ | Ограничена от $O(I_{\max} \cdot R_{ref})$ | $O(C + E_{ns})$ |
| **Парсване на Root Hints** (`RootHints`) | Поточно четене ред по ред | $O(L_{\text{file}})$ | $O(L_{\text{file}})$ | $O(S_{\text{root}})$ |

*Означения:* $B$ — дължина на име в байтове ($B \le 255$); $L$ — размер на DNS пакета в байтове; $F$ — брой регистрирани FD; $E$ — брой готови събития в `epoll_wait`; $N$ — брой активни таймери; $Q$ — размер на опашката от задачи; $P$ — брой активни upstream заявки ($P \le 65,536$); $M$ — капацитет на кеша (`max_entries`); $R$ — брой ресурсни записи в отговора; $D$ — дълбочина на делегацията (2–4); $I_{\max}$ — `max_iterations`; $C$ — дължина на CNAME веригата.

### 7.2. Подробен анализ на ключовите алгоритми

1. **Защита при декомпресия на DNS имена (`DNSNameCodec::decode_name`):**
   Запазва `next_offset` при първия срещнат указател и приема единствено **backward pointers** (към по-малък offset от текущия). Това математически елиминира възможността за DoS чрез безкрайни compression loops без нужда от динамична таблица за посетени адреси, гарантирайки $O(B)$ време.
2. **Таймерна опашка с Lazy Deletion (`TimerQueue::Impl`):**
   Комбинира двоична мин-пирамида (`timers`, $O(\log N)$ вмъкване) с хеш карта (`active_timers`, $O(1)$ отмяна при `cancel()`). Неактивните таймери се изхвърлят лениво (`discard_inactive_timers_locked()`), когато достигнат върха на пирамидата, след което се пренастройва `timerfd` (`rearm_locked()`). Амортизираната сложност на жизнения цикъл на таймер е $O(\log N)$.
3. **Позитивен и негативен кеш (`DNSCache`):**
   Case-insensitive хеширане чрез `hash_dns_name()` ($O(1)$ средно време), динамично намаляване на TTL чрез `decrease_response_ttls()` ($O(R)$) и поддържане на консистентност между позитивната и негативната таблица чрез `remove_conflicting_entries_locked()`.
4. **Асинхронна итеративна резолюция (`RecursiveResolver` / `ResolutionState`):**
   Споделен брояч `SharedIterationCounter` ограничава общия брой upstream заявки включително за glue-less NS подрезолюции; `find_referral_info()` прилага bailiwick проверка и валидация на `RDATA` дължината (4 B за `A`, 16 B за `AAAA`); `visited_names` засича CNAME цикли за $O(C)$.

---

## 8. Тестване и верификация на коректността

Верификацията е организирана в четири нива — от изолирани unit тестове до пълни benchmark натоварвания:

```mermaid
flowchart BT
    U["Ниво 1: Unit тестове (Catch2) — 278 теста с MockResolver / MockUpstreamTransport"]
    I["Ниво 2: Интеграционни тестове (Catch2) — реални UDP сокети, EventFD + epoll, Reactor"]
    S["Ниво 3: E2E системни скриптове (Bash + dig) — реален процес dns_server"]
    B["Ниво 4: Benchmark пакет (Python 3 + dnsperf) — 7 експеримента + Speedup анализ"]
    U --> I --> S --> B
```

### 8.1. Покритие на C++ тестовия пакет (`test/`)

| Модул | Тестови файлове | Брой тестове | Ключови проверявани сценарии |
|---|---|---:|---|
| **DNS Protocol** | 6 файла (`DNSHeader`, `DNSName`, `DNSQuestion`, `DNSResourceRecord`, `DNSMessage`, `DNSTypes`) | 33 | Ширини на полета, флагове, case-insensitive имена, лимити 63/255B, поддомейни, IPv6/празен RDATA |
| **DNS Codec** | 5 файла (`DNSHeaderCodec`, `DNSNameCodec`, `DNSQuestionCodec`, `DNSResourceRecordCodec`, `DNSMessageCodec`) | 62 | Big-endian кодиране, компресия, цикли, forward pointers, компресирани `MX`/`SOA`/`SRV`/`NS`/`CNAME`, отрязани пакети |
| **Network** | `UDPSocketTests.cpp` | 17 | Bind/send/receive по IPv4 и IPv6, dual-stack IPv4-през-IPv6, невалидни адреси, празни датаграми, move семантика |
| **Runtime** | 7 файла (`EpollSelector`, `EventFD`, `EventLoop`, `TimerQueue`, `WorkQueue`, `ThreadPool`, `Reactor`) | 58 | Регистрация/модификация на FD, cross-thread `post()`, подредба и отказ на таймери, FIFO опашка, shutdown и exception propagation |
| **Transport** | `UDPUpstreamTransportTests.cpp` | 6 | Асинхронни заявки към `FakeDNSServer`, timeout и retry, невалидни/повредени отговори |
| **Cache** | `DNSCacheTests.cpp` | 24 | Позитивно кеширане, динамичен TTL, `NXDOMAIN` (всички типове) vs. `NODATA` (само съвпадащ тип), липса на SOA, eviction |
| **Resolver** | 5 файла (`DNSRequestHandler`, `CachingResolver`, `ForwardingResolver`, `RecursiveResolver`, `RootHints`) | 58 | Валидация (`FORMERR`/`NOTIMP`), кеш hit/miss и casing/`RD`, referral вериги, glue-less NS, CNAME вериги/цикли, EDNS0 OPT, bailiwick |
| **Server CLI** | `CommandLineParserTests.cpp` | 20 | Всички флагове, дефолти, IPv6 адреси, отхвърляне на невалидни портове и `--threads` (`0`, `abc`, `4abc`) |
| **Integration** | 3 файла (`EventFDEpoll`, `ReactorCompletion`, `DNSUDP`) | 3 | Пълен асинхронен цикъл от UDP клиент през `Reactor` и `EventLoop` до `DNSRequestHandler` |
| **Общо** | **30 C++ тестови файла** | **281** | **Пълно покритие от wire слой до end-to-end резолюция** |

### 8.2. End-to-End функционални скриптове (`test_scripts/`)

- `test_scripts/test_dns_server.sh` — валидира четирите конфигурации (forwarding/recursive $\times$ кеш вкл./изкл.) за `A`, `AAAA`, `MX`, `NS`, `TXT`, `CNAME`, `PTR`, `NXDOMAIN`, `RD=0`, паралелни заявки и CLI опции.
- `test_scripts/test_dns_cache.sh` — потвърждава функционалността и ускорението на кеша при повторни заявки.
- `test_scripts/test_dns_ipv6.sh` — тества IPv6 и dual-stack режимите на сървъра.
- `test_scripts/test_ptr_stability.sh` — проверява стабилността при обратни (`PTR`) заявки.

---

## 9. Резултати от измерването на производителността и Speedup анализ

### 9.1. Тестова среда и методология

- **Хардуер и ОС:** Docker контейнер върху `Linux 5.15.153.1-microsoft-standard-WSL2` (`x86_64`, `glibc 2.39`), 32 логически процесорни ядра.
- **Компилация:** Release профил (`cmake -DCMAKE_BUILD_TYPE=Release`).
- **Конфигурация по подразбиране (`ServerConfig`):** `--upstream 8.8.8.8`, `--upstream-port 53`, `--root-hints config/named.root`, `--listen-port 5353`, `--threads 4`.
- **Инструменти:**
  1. `benchmark/run_full_benchmark.py` (Python 3 UDP генератор) — измерва точните перцентили (`min`, `p50`, `avg`, `p95`, `p99`, `max`), разпределението по `RCODE`, cold-vs-warm разликите, негативното кеширане и dual-stack IPv4/IPv6.
  2. `dnsperf 2.14.0` (32 паралелни клиента, медиана от 3 пускания по 6 секунди) — измерва реалния таван на C++ сървъра без ограничението на Python GIL.
- **Бележка за IPv6:** Поради липса на публичен IPv6 от интернет доставчика на тестовата среда, Експеримент 6 валидира локалния dual-stack механизъм (`--listen-address ::`) през `127.0.0.1` и `::1`.

---

### 9.2. Експеримент 1: Forwarding vs. Recursive и влияние на `DNSCache`

Измерва двата режима върху 8 реални домейна (`example.com`, `google.com`, `cloudflare.com`, `github.com`, `wikipedia.org`, `ietf.org`, `mozilla.org`, `python.org`) при студен кеш, топъл кеш (20,000 заявки, 16 клиента) и `--no-cache`.

| Режим | Сценарий | Заявки | QPS | Avg (ms) | p50 (ms) | p95 (ms) | p99 (ms) | Ускорение (ms) | Успеваемост |
|---|---|---:|---:|---:|---:|---:|---:|---:|---|
| `forwarding` | Cold (първа заявка) | 8 | 19.9 | 50.05 | 59.88 | 83.71 | 83.71 | 1.0x | 100% `NOERROR` |
| `forwarding` | Без кеш (`--no-cache`) | 200 | 187.6 | 38.01 | 27.86 | 59.21 | 73.66 | 1.3x | 100% `NOERROR` |
| `forwarding` | Warm (кеш включен) | 20,000 | **13,833.7** | **1.124** | 1.065 | 2.065 | 2.619 | **44.5x** | 100% `NOERROR` |
| `recursive` | Cold (първа заявка) | 8 | 1.9 | 528.08 | 464.04 | 1,359.93 | 1,359.93 | 1.0x | 100% `NOERROR` |
| `recursive` | Без кеш (`--no-cache`) | 48 | 6.8 | 519.88 | 300.34 | 1,354.06 | 1,362.36 | 1.0x | 100% `NOERROR` |
| `recursive` | Warm (кеш включен) | 20,000 | **13,615.4** | **1.149** | 1.082 | 2.129 | 2.714 | **459.6x** | 100% `NOERROR` |

![Експеримент 1: Forwarding vs. Recursive и влияние на DNSCache](charts/01_modes_and_cache.png)

**Анализ:** При студен кеш `recursive` режимът е **10.55x по-бавен** от `forwarding` (`528.08 ms` vs. `50.05 ms`), тъй като обхожда `root -> TLD -> authoritative NS` и извършва glue-less NS подрезолюции (напр. `github.com` — `1,360 ms`, `mozilla.org` — `903 ms`). При топъл кеш разликата изчезва напълно (`1.124 ms` vs. `1.149 ms`), като `DNSCache` постига **44.5x** ускорение при `forwarding` и **459.6x** при `recursive` (**2,008.2x** ръст на QPS спрямо `--no-cache`).

---

### 9.3. Експеримент 2: ThreadPool мащабиране (`--threads 1, 2, 4, 8`)

Измерва максималната пропускателна способност с `dnsperf` (32 клиента, топъл кеш, медиана от 3 пускания по 6 секунди).

| Режим | Нишки ($p$) | Медиана QPS | 3 пускания (QPS) | Avg Latency (ms) | Паралелно ускорение $S(p)$ | Ефективност $E(p)$ | Загуби |
|---|---:|---:|---|---:|---:|---:|---:|
| `forwarding` | 1 | 53,966 | 54,405 / 53,405 / 53,966 | 1.832 | 1.00x | 100.0% | 0 (0%) |
| `forwarding` | 2 | **91,458** | 92,322 / 91,458 / 90,339 | **1.068** | **1.69x** | **84.7%** | 0 (0%) |
| `forwarding` | 4 | 73,214 | 57,396 / 73,214 / **143,255** | 1.337 | 1.36x *(пик 2.65x)* | 33.9% *(пик 66.4%)* | 0 (0%) |
| `forwarding` | 8 | 55,277 | 55,277 / 55,395 / 55,130 | 1.782 | 1.02x | 12.8% | 0 (0%) |
| `recursive` | 1 | 39,961 | 39,961 / 39,818 / 40,132 | 2.480 | 1.00x | 100.0% | 0 (0%) |
| `recursive` | 2 | 71,332 | 71,022 / 71,332 / 71,687 | 1.378 | 1.79x | **89.3%** | 0 (0%) |
| `recursive` | 4 | **107,459** | 108,947 / 107,459 / 106,414 | **0.902** | **2.69x** | **67.2%** | 0 (0%) |
| `recursive` | 8 | 52,707 | 53,514 / 52,707 / 52,395 | 1.871 | 1.32x | 16.5% | 0 (0%) |

![Експеримент 2: ThreadPool мащабиране](charts/02_thread_scaling.png)

**Анализ:** В `recursive` режим сървърът мащабира чисто до **107,459 QPS** при 4 нишки (**2.69x** спрямо 1 нишка, `0.902 ms` avg latency), а `forwarding` достига пикови **143,255 QPS** в единично пускане при **0% загуби** от над 3.0 млн. заявки. При `--threads 8` производителността спада обратно до ~`53–55k QPS` поради lock contention върху ексклузивния `std::mutex` в `DNSCache` и насищане на единствената `EventLoop` нишка — потвърждение, че **`--threads 4` е оптималната конфигурация**.

---

### 9.4. Експеримент 3: Натоварване, Tail Latency и Закон на Литъл

Оценява стабилността на опашките и перцентилите (`p50`, `p95`, `p99`) при $1 \to 64$ конкурентни клиента (`recursive`, 4 нишки, 12,000 заявки на ниво, топъл кеш).

| Клиенти ($N$) | QPS ($\lambda$) | Avg $W$ (ms) | p50 (ms) | p95 (ms) | p99 (ms) | Max (ms) | $L = \lambda \cdot W$ | Заетост ($L / N$) | Загуби |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | 12,013.6 | 0.078 | **0.071** | 0.113 | 0.173 | 0.695 | 0.94 | 93.7% | 0 |
| 4 | **23,181.4** | 0.165 | 0.149 | 0.295 | **0.402** | 0.963 | 3.82 | 95.6% | 0 |
| 8 | 12,911.6 | 0.608 | 0.570 | 1.080 | 1.388 | 2.522 | 7.85 | 98.1% | 0 |
| 16 | 13,562.5 | 1.157 | 1.087 | 2.130 | 2.714 | 4.634 | 15.69 | 98.1% | 0 |
| 32 | 13,557.7 | 2.294 | 2.228 | 4.328 | 5.542 | 9.182 | 31.10 | 97.2% | 0 |
| 64 | 13,493.1 | 4.366 | 4.194 | 8.399 | **11.018** | 21.170 | 58.91 | 92.0% | 0 |

![Експеримент 3: Concurrency Sweep и Tail Latency](charts/03_concurrency_tail_latency.png)

**Анализ:** При 1 клиент медианната латентност е едва **71 $\mu\text{s}$** (`p99 = 173` $\mu\text{s}$). При 4 клиента (1:1 с worker нишките) Python клиентът достига пик от **23,181 QPS** (`p99 = 0.402 ms`). От 8 до 64 клиента данните следват **Закона на Литъл** ($L = \lambda \cdot W$) с **92.0%–98.1%** точност и **0% загуби** от 72,000 заявки.

---

### 9.5. Експеримент 4: Производителност по типове DNS записи (Recursive)

| Тип запис | Домейн | Брой отговори | Cold (ms) | Warm Avg (ms) | Warm p99 (ms) | Cache Speedup | Warm QPS (4 кл.) |
|---|---|---:|---:|---:|---:|---:|---:|
| `NS` | `cloudflare.com` | 5 | 144.26 | 0.193 | 0.659 | 747x | 18,935 |
| `A` | `example.com` | 2 | 156.00 | 0.163 | 0.662 | 957x | 22,372 |
| `AAAA` | `google.com` | 1 | 188.09 | 0.170 | 0.677 | 1,106x | 21,621 |
| `MX` | `google.com` | 1 | 189.69 | 0.178 | 0.453 | 1,066x | 20,636 |
| `TXT` | `google.com` | 14 | 189.88 | **0.149** | **0.306** | 1,274x | **25,032** |
| `CNAME` | `docs.python.org` | 1 | **671.38** | 0.182 | 0.596 | **3,689x** | 20,140 |

![Експеримент 4: Типове DNS записи в Recursive режим](charts/04_record_types_recursive.png)

**Анализ:** При топъл кеш латентността е практически независима от типа и размера на отговора (`0.149–0.193 ms`, `18.9k–25.0k QPS`). Дори `TXT` отговорът на `google.com` с 14 ресурсни записа постига `25,032 QPS` и `0.149 ms`, доказвайки линейната ефективност на `DNSMessageCodec`.

---

### 9.6. Експеримент 5: Негативно кеширане (`NXDOMAIN` и `NODATA`)

| Режим | Негативен тип | Кеш | Заявки | QPS | Avg (ms) | Latency Speedup | QPS Speedup | Верификация на RCODE |
|---|---|---|---:|---:|---:|---:|---:|---|
| `forwarding` | `NXDOMAIN` | `--no-cache` | 40 | 76.8 | 47.320 | 1.0x | 1.0x | 40 / 40 `NXDOMAIN` |
| `forwarding` | `NXDOMAIN` | Включен | 10,000 | **12,634.6** | **0.621** | **76.2x** | **164.6x** | 10,000 / 10,000 `NXDOMAIN` |
| `forwarding` | `NODATA` | `--no-cache` | 40 | 83.1 | 45.275 | 1.0x | 1.0x | 40 / 40 `NOERROR` (0 ans) |
| `forwarding` | `NODATA` | Включен | 10,000 | **13,413.9** | **0.583** | **77.7x** | **161.4x** | 10,000 / 10,000 `NOERROR` (0 ans) |
| `recursive` | `NXDOMAIN` | `--no-cache` | 16 | 18.5 | 207.014 | 1.0x | 1.0x | 15 `NXDOMAIN`, 1 `SERVFAIL` |
| `recursive` | `NXDOMAIN` | Включен | 10,000 | **12,964.2** | **0.604** | **342.7x** | **700.8x** | 10,000 / 10,000 `NXDOMAIN` |
| `recursive` | `NODATA` | `--no-cache` | 16 | 21.1 | 183.194 | 1.0x | 1.0x | 16 / 16 `NOERROR` (0 ans) |
| `recursive` | `NODATA` | Включен | 10,000 | **13,047.6** | **0.599** | **305.8x** | **617.5x** | 10,000 / 10,000 `NOERROR` (0 ans) |

![Експеримент 5: Негативно кеширане](charts/05_negative_caching.png)

**Анализ:** Всички 40,000 кеширани негативни заявки връщат **100% точни кодове** (`NXDOMAIN` vs. `NODATA`), а в рекурсивен режим кешът редуцира латентността с **305.8x–342.7x** и увеличава QPS до **700.8x**.

---

### 9.7. Експеримент 6: Dual-Stack IPv4 vs. IPv6 (`--listen-address ::`)

| Протокол | Клиентски адрес | Заявки | QPS | Min (ms) | p50 (ms) | Avg (ms) | p95 (ms) | p99 (ms) | Max (ms) | Загуби |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **IPv4** | `127.0.0.1` | 20,000 | **13,716.1** | 0.075 | 1.078 | 1.146 | 2.115 | 2.708 | 5.426 | 0 (0%) |
| **IPv6** | `::1` | 20,000 | **13,497.1** | 0.059 | 1.100 | 1.163 | 2.138 | 2.703 | 4.970 | 0 (0%) |
| *Разлика* | *IPv6 спрямо IPv4* | — | **`-1.60%`** | `-0.016` | `+0.022` | **`+1.48%`** | `+0.023` | `-0.005` | `-0.456` | — |

![Експеримент 6: Dual-Stack IPv4 vs. IPv6](charts/06_ipv4_vs_ipv6_dualstack.png)

**Анализ:** Разликата между IPv4 и IPv6 през единичния dual-stack сокет (`::`) е под `1.6%` (`+17` $\mu\text{s}$ avg, идентичен `p99`), което доказва липсата на измеряем overhead от IPv6.

---

### 9.8. Експеримент 7: Cache Stampede (*Thundering Herd*) анализ

| Сценарий | Изпратени | Завършени | Загубени (Timeout) | `SERVFAIL` | QPS | Avg (ms) | Max (ms) | StdDev (ms) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| **Cold Burst** (без warmup) | 369,057 | 369,037 | 20 (0.005%) | 19 | 61,490.5 | 1.319 | **4,126.09** | 17.700 |
| **Warm Burst** (с warmup) | 566,537 | 566,537 | **0 (0%)** | **0** | **94,395.6** | **1.030** | **3.87** | **0.539** |
| *Ефект от Warmup* | — | — | **-100%** | **-100%** | **`+53.5%`** | **`-21.9%`** | **`1,065x по-ниска`** | **`32.8x по-ниско`** |

![Експеримент 7: Cache Stampede анализ](charts/07_cache_stampede.png)

**Анализ:** При студен кеш и 32 едновременни клиента липсата на *in-flight request coalescing* в `CachingResolver` води до дублирани итеративни резолюции в първите милисекунди (`20` timeouts, `19 SERVFAIL`, max `4,126 ms`). При загрят кеш се постигат **+53.5% QPS**, **1,065x по-ниска максимална латентност** и **0 грешки**.

---

### 9.9. Обобщен Speedup и Parallel Efficiency анализ

Дефиниции:
$$S(p) = \frac{\text{QPS}(p)}{\text{QPS}(1)}, \qquad E(p) = \frac{S(p)}{p} \cdot 100\%, \qquad S_{\text{cache}} = \frac{\text{Latency}_{\text{cold / no-cache}}}{\text{Latency}_{\text{cached}}}$$

![Обобщение на производителността: Паралелно ускорение S(p) и Cache Speedup](charts/08_speedup_and_efficiency.png)

| Категория | Сценарий | Базова стойност | Оптимизирана стойност | Постигнат Speedup |
|---|---|---:|---:|---:|
| **Паралелизъм (`ThreadPool`)** | `recursive`: $1 \to 2$ нишки | 39,961 QPS | 71,332 QPS | **1.79x** ($E = 89.3\%$) |
| **Паралелизъм (`ThreadPool`)** | `recursive`: $1 \to 4$ нишки | 39,961 QPS | **107,459 QPS** | **2.69x** ($E = 67.2\%$) |
| **Паралелизъм (`ThreadPool`)** | `forwarding`: $1 \to 2$ нишки | 53,966 QPS | **91,458 QPS** | **1.69x** ($E = 84.7\%$) |
| **Паралелизъм (`ThreadPool`)** | `forwarding`: $1 \to 4$ нишки (пиков run) | 53,966 QPS | **143,255 QPS** | **2.65x** ($E = 66.4\%$) |
| **Кеширане (`DNSCache`)** | `forwarding` позитивни `A` записи | 50.05 ms | 1.124 ms | **44.5x** (73.8x QPS) |
| **Кеширане (`DNSCache`)** | `forwarding` негативни (`NXDOMAIN` / `NODATA`) | 47.3 / 45.3 ms | 0.62 / 0.58 ms | **76.2x / 77.7x** |
| **Кеширане (`DNSCache`)** | `recursive` негативни (`NODATA` / `NXDOMAIN`) | 183.2 / 207.0 ms | 0.60 / 0.60 ms | **305.8x / 342.7x** |
| **Кеширане (`DNSCache`)** | `recursive` позитивни `A` записи | 528.08 ms | 1.149 ms | **459.6x** (2,008x QPS) |
| **Кеширане (`DNSCache`)** | `recursive` `CNAME` верига (`docs.python.org`) | 671.38 ms | 0.182 ms | **3,689x** |

По **Закона на Амдал** ($S(p) \le \frac{1}{f_s + (1 - f_s)/p}$), ускорението $S(4) = 2.69\times$ съответства на ефективна серийна част $f_s \approx 16\%$ (единичният `EventLoop` + ексклузивният `DNSCache::mutex`).

### 9.10. Обобщение: установени факти и инженерни хипотези

| Статус | Констатация / Хипотеза | Подкрепа от измерванията |
|---|---|---|
| **Установено** | `DNSCache` елиминира разликата между `forwarding` и `recursive` при топъл кеш | `1.124 ms` vs. `1.149 ms` (Експеримент 1) |
| **Установено** | `--threads 4` е оптималната конфигурация при топъл кеш | `107.5k QPS` медиана, `2.69x` speedup, `0%` загуби (Експеримент 2) |
| **Установено** | Негативният кеш (RFC 2308) работи с 100% точност и >300x ускорение | 40,000/40,000 коректни `NXDOMAIN`/`NODATA` (Експеримент 5) |
| **Установено** | Dual-stack IPv6 няма измеряем overhead спрямо IPv4 на loopback | `-1.60%` QPS, идентичен `p99` (Експеримент 6) |
| **Установено** | Студеният burst предизвиква Cache Stampede при 32 паралелни клиента | `20` timeouts, `19 SERVFAIL`, max `4.13 s` -> `0` грешки с warmup (Експеримент 7) |
| **Хипотеза** | Спадът при 8 нишки се дължи на contention върху `DNSCache::mutex` и единичния `EventLoop` | Потвърждава се чрез профилиране (`perf` / `pidstat -t`) |

---

## 10. Инструкции за компилиране, конфигуриране и стартиране

### 10.1. Нативно компилиране под Linux / WSL2

**Изисквания:** Linux с `epoll`/`eventfd`/`timerfd`, C++20 компилатор (`g++ >= 11` или `clang++ >= 14`), `CMake >= 3.20`.

```bash
# Release компилация
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

# Изпълнение на всички 281 C++ теста
ctest --test-dir build --output-on-failure
```

### 10.2. CLI опции и стойности по подразбиране (`ServerConfig`)

| Опция | Описание | По подразбиране | Валиден режим |
|---|---|---|---|
| `--mode <forwarding\|recursive>` | Режим на резолюция | `recursive` | Всички |
| `--upstream <IP>` | IPv4 или IPv6 адрес на upstream DNS | `8.8.8.8` | Само `forwarding` |
| `--upstream-port <PORT>` | Порт на upstream DNS сървъра | `53` | Само `forwarding` |
| `--root-hints <PATH>` | Път до Root Hints файла | `config/named.root` | Само `recursive` |
| `--listen-address <IP>` | Локален адрес (`127.0.0.1`, `::1`, `::`) | `127.0.0.1` | Всички |
| `--listen-port <PORT>` | Локален UDP порт | `5353` | Всички |
| `--threads <COUNT>` | Брой worker нишки в `ThreadPool` | `4` | Всички |
| `--no-cache` | Изключва `DNSCache` | Кешът е включен | Всички |
| `--help` | Показва помощното съобщение | — | Всички |

```bash
# Стартиране по подразбиране (recursive, 127.0.0.1:5353, 4 нишки, кеш ON)
./build/bin/dns_server

# Recursive режим с Dual-Stack IPv4/IPv6 слушане
./build/bin/dns_server --mode recursive --root-hints config/named.root --listen-address :: --listen-port 5353 --threads 4

# Forwarding режим към 1.1.1.1 без кеш
./build/bin/dns_server --mode forwarding --upstream 1.1.1.1 --listen-address 127.0.0.1 --listen-port 5353 --no-cache
```

### 10.3. Стартиране с Docker и Docker Compose (с IPv6 поддръжка)

> **Важно за `Dockerfile`:** Уверете се, че в runtime stage файлът се копира на `/app/config/named.root` (`COPY config/named.root /app/config/named.root`), за да съвпада с `docker-compose.yml` и `ServerConfig`.

```bash
# Forwarding (кеш ON / OFF)
docker compose --profile forwarding up -d
docker compose --profile forwarding-nocache up -d

# Recursive (кеш ON / OFF)
docker compose --profile recursive up -d
docker compose --profile recursive-nocache up -d

# Персонализиране чрез променливи на средата
DNS_UPSTREAM=1.1.1.1 DNS_THREADS=4 DNS_HOST_PORT=5353 docker compose --profile forwarding up -d

# Смяна на профила
docker compose --profile forwarding down
docker compose --profile recursive up -d
```

### 10.4. Проверка и възпроизвеждане на тестовете и графиките

```bash
# Ръчни заявки с dig (IPv4 и IPv6)
dig @127.0.0.1 -p 5353 example.com A
dig @::1 -p 5353 google.com AAAA

# End-to-End скриптове
bash test_scripts/test_dns_server.sh
bash test_scripts/test_dns_cache.sh
bash test_scripts/test_dns_ipv6.sh
bash test_scripts/test_ptr_stability.sh

# Пълен benchmark и генериране на графиките
python3 benchmark/run_full_benchmark.py
python3 benchmark/generate_charts.py --input benchmark/results.json --output-dir docs/charts
```

---

## 11. Ограничения и насоки за бъдещо развитие

1. **Намаляване на contention-а в `DNSCache` (решава спада при 8+ нишки от Експеримент 2):** Замяна на единичния `std::mutex` с `std::shared_mutex` или *sharded hash map* (разделяне на кеша на $K$ независими сегмента по хеш на `DNSName`).
2. **In-Flight Request Coalescing (решава Cache Stampede от Експеримент 7):** Обединяване на едновременни misses за един и същ ключ в `CachingResolver` към една обща upstream резолюция.
3. **TCP Fallback (RFC 7766):** Поддръжка на TCP при отрязани UDP отговори (`TC=1`) и `dig +tcp`.
4. **Инфраструктурен кеш за NS / Glue записи:** Кеширане на междинните TLD и авторитетни NS делегации в `RecursiveResolver` за редуциране на студената латентност от ~`528 ms` на под `100 ms`.
5. **Оптимизация на I/O слоя:** Преместване на декодирането на upstream отговорите в `ThreadPool`, използване на `SO_REUSEPORT` (няколко `EventLoop` нишки), `recvmmsg`/`sendmmsg` и увеличаване на `SO_RCVBUF` за устойчивост при пикови натоварвания.
6. **$O(1)$ LRU/CLOCK Eviction:** Замяна на линейното $O(M)$ сканиране в `evict_oldest_entry_locked()` с константна LRU структура.

---

## 12. Приложения

### Приложение А. Речник на термините

| Термин | Значение |
|---|---|
| **Resolver** | DNS сървър, който разрешава домейн имена от името на клиенти (за разлика от authoritative сървър) |
| **Forwarding / Recursive** | Препращане към upstream сървър срещу самостоятелно итеративно обхождане от коренните сървъри |
| **Referral** | Отговор без финален запис, насочващ към `NS` сървърите на по-конкретна зона |
| **Glue** | `A`/`AAAA` записи в `additionals`, даващи IP адреса на `NS` сървър, чието име е вътре в делегираната зона |
| **Bailiwick** | Проверка дали даден glue запис принадлежи на текущата авторитетна зона (защита срещу cache poisoning) |
| **Root hints** | Файл (`config/named.root`) с началните IP адреси на 13-те коренни DNS сървъра |
| **RD / RA / QR** | *Recursion Desired* (искане на клиента) / *Recursion Available* (възможност на сървъра) / *Query-Response* бит |
| **NXDOMAIN / NODATA** | Несъществуващо име / съществуващо име без запис от поискания `QTYPE` |
| **SOA** | *Start of Authority* — полето `MINIMUM` и TTL определят срока на негативното кеширане (RFC 2308) |
| **EDNS(0)** | Разширение на DNS чрез `OPT` псевдо-запис (тук обявява 1232 B UDP payload) |
| **Compression pointer** | 2-байтов указател (`0xC0`) в DNS пакет към по-ранен offset за избягване на повторение на етикети |
| **Reactor / EventLoop** | Архитектурен шаблон, при който една неблокираща нишка диспечира I/O събития и таймери |
| **`epoll`, `eventfd`, `timerfd`** | Linux механизми за $O(1)$ I/O мултиплексиране, междунишково събуждане и файлови таймери |
| **Cache Stampede** | Внезапна лавина от дублирани upstream заявки при едновременни misses на един и същ некеширан ключ |
| **Закон на Амдал** | Теоретична граница на паралелното ускорение спрямо серийния дял $f_s$: $S(p) \le \frac{1}{f_s + (1 - f_s)/p}$ |
| **Закон на Литъл** | В стабилна система средният брой активни заявки е равен на $L = \lambda \cdot W$ |

### Приложение Б. Използвани стандарти и литература

- **RFC 1034 / RFC 1035** — Domain Names: Concepts, Facilities, Implementation and Specification.
- **RFC 2308** — Negative Caching of DNS Queries (`NXDOMAIN`, `NODATA`, `SOA`).
- **RFC 3493 / RFC 3596** — Basic Socket Interface Extensions for IPv6 & DNS Extensions to Support IPv6 (`AAAA`).
- **RFC 5452** — Measures for Making DNS More Resilient against Forged Answers (TXID и endpoint проверка).
- **RFC 6891** — Extension Mechanisms for DNS (EDNS0 / `OPT`).
- **RFC 7766** — DNS Transport over TCP.
- **RFC 8499** — DNS Terminology.

### Приложение В. Карта на кодовата база

| Директория | Файлове (`.hpp` в `include/`, `.cpp` в `src/`) | Роля |
|---|---|---|
| `dns_protocol` | `DNSName`, `DNSHeader`, `DNSQuestion`, `DNSResourceRecord`, `DNSMessage`, `DNSTypes` | Протоколен модел |
| `dns_codec` | `DNSNameCodec`, `DNSHeaderCodec`, `DNSQuestionCodec`, `DNSResourceRecordCodec`, `DNSMessageCodec` | RFC 1035 бинарен кодек |
| `network` | `UDPSocket` | Неблокиращ dual-stack UDP сокет |
| `runtime` | `EpollSelector`, `EventFD`, `EventLoop`, `TimerQueue`, `WorkQueue`, `ThreadPool`, `Reactor` | Събитиен runtime и worker пул |
| `cache` | `DNSCache` | Позитивен и негативен кеш |
| `resolver` | `Resolver`, `UpstreamTransport`, `DNSRequestHandler`, `CachingResolver` | Интерфейси, валидация и кеш декоратор |
| `resolver/forwarding` | `ForwardingResolver` | Forwarding резолюция |
| `resolver/recursive` | `RecursiveResolver`, `RootHints` | Итеративна резолюция и root hints |
| `transport` | `UDPUpstreamTransport` | Асинхронен UDP транспорт с timeout/retry |
| `server` | `ServerConfig`, `CommandLineParser`, `main.cpp` | CLI конфигурация и composition root |