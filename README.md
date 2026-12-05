# daemon-agent

Распределённый сервис сбора, агрегации и визуализации инфраструктурных метрик.

Лёгкий C++‑агент (daemon) собирает системные метрики на хосте и отправляет их по
HTTP на центральный сервер. Сервер принимает снапшоты, раскладывает их в набор
временных рядов и сохраняет в PostgreSQL. Визуализация выполняется в Grafana,
которая читает ту же базу данных.

## Возможности

- Легковесный агент‑демон на C++17 с асинхронным вводом‑выводом (Boost.Asio).
- Сбор метрик из `/proc`: CPU (суммарно и по ядрам), память, сетевые интерфейсы,
  load average и uptime.
- Отправка метрик на сервер по HTTP с настраиваемым интервалом.
- Высокопроизводительный парсер сетевых логов на `std::string_view`,
  минимизирующий аллокации памяти (компонент `common`).
- Серверный приём метрик и сохранение временных рядов в PostgreSQL.
- Готовый стек визуализации: PostgreSQL + Grafana через `docker-compose`
  с автоматическим провижинингом датасорса и дашборда.

## Архитектура

```
┌────────────┐   HTTP POST    ┌──────────────────┐    SQL    ┌────────────┐
│ daemon-    │  /api/v1/      │ daemon-agent-    │  INSERT   │ PostgreSQL │
│ agent      │ ─────────────► │ server           │ ────────► │            │
│ (сборщик)  │   JSON         │ (HTTP/приём/БД)  │           └─────┬──────┘
└────────────┘                └──────────────────┘                 │
                                                                   │ SELECT
                                                            ┌──────▼──────┐
                                                            │  Grafana    │
                                                            └─────────────┘
```

- **agent** — собирает метрики из `/proc` и раз в `interval_seconds` отправляет
  JSON‑снапшот на сервер.
- **server** — асинхронный HTTP/1.1 сервер; принимает `POST /api/v1/metrics`,
  разбирает JSON, разворачивает его в плоские временные ряды и пишет в PostgreSQL.
- **common** — общий header‑only код: структуры метрик, JSON‑сериализация,
  парсер логов, константы версии.

## Стек и зависимости

- C++17, CMake ≥ 3.16
- Boost.Asio (`libboost-all-dev`)
- PostgreSQL и libpqxx (`libpqxx-dev`) — только для сервера
- Docker и Docker Compose — для стека БД и Grafana

Системные зависимости устанавливаются пакетами:

```bash
sudo apt install libboost-all-dev libpqxx-dev
```

## Структура репозитория

```
.
├── CMakeLists.txt          # корневая сборка
├── common/                 # общий header-only код
│   └── include/common/     # метрики, JSON, парсер логов, версия
├── agent/                  # агент-сборщик
│   └── src/
│       ├── app/            # цикл демона
│       ├── collector/      # чтение /proc и сбор метрик
│       ├── config/         # загрузка конфигурации
│       └── transport/      # асинхронный HTTP-клиент
├── server/                 # центральный сервер
│   └── src/
│       ├── http/           # HTTP-сервер
│       ├── json/           # минимальный JSON-парсер
│       ├── ingest/         # разбор снапшота в временные ряды
│       └── db/             # запись в PostgreSQL (libpqxx)
└── deploy/                 # развёртывание
    ├── docker-compose.yml  # PostgreSQL + Grafana
    ├── initdb/             # SQL-схема
    ├── grafana/            # провижининг датасорса и дашборда
    ├── agent.conf          # пример конфигурации агента
    └── daemon-agent.service# systemd-юнит агента
```

## Сборка

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

В результате собираются два исполняемых файла:

- `build/agent/daemon-agent` — агент;
- `build/server/daemon-agent-server` — сервер.

## Запуск

### 1. База данных и Grafana

```bash
cd deploy
docker compose up -d
```

После старта:

- PostgreSQL — `localhost:5432` (БД `metrics`, пользователь `daemon_agent`);
- Grafana — <http://localhost:3000> (`admin` / `admin`).

Схема таблицы создаётся автоматически из `deploy/initdb/01_schema.sql`, а
датасорс и дашборд — из `deploy/grafana/provisioning/`.

### 2. Сервер

```bash
./build/server/daemon-agent-server \
    --address 0.0.0.0 \
    --port 8080 \
    --db-connection "host=127.0.0.1 port=5432 dbname=metrics user=daemon_agent password=daemon_agent"
```

Сервер при старте подключается к PostgreSQL и создаёт схему, если её ещё нет.

### 3. Агент

```bash
./build/agent/daemon-agent --config deploy/agent.conf
```

## Конфигурация

### Агент (`agent.conf`)

Формат `key = value`; строки, начинающиеся с `#`, игнорируются.

| Ключ               | По умолчанию       | Описание                                    |
|--------------------|--------------------|---------------------------------------------|
| `server_host`      | `127.0.0.1`        | Адрес центрального сервера                  |
| `server_port`      | `8080`             | Порт сервера                                |
| `metrics_path`     | `/api/v1/metrics`  | Эндпоинт приёма метрик                      |
| `interval_seconds` | `5`                | Интервал сбора и отправки метрик, в секундах|

### Сервер (аргументы командной строки)

| Аргумент          | По умолчанию                    | Описание                        |
|-------------------|---------------------------------|---------------------------------|
| `--address`       | `0.0.0.0`                       | Адрес прослушивания             |
| `--port`          | `8080`                          | Порт прослушивания              |
| `--db-connection` | строка подключения к `localhost`| libpq‑строка подключения к БД   |
| `-h`, `--help`    | —                               | Показать справку                |

## Формат метрик

Агент отправляет JSON‑снапшот вида:

```json
{
  "cpu": {
    "aggregate": { "user": 0, "nice": 0, "system": 0, "idle": 0,
                   "iowait": 0, "irq": 0, "softirq": 0, "steal": 0 },
    "cores": [ { "user": 0, "nice": 0, "system": 0, "idle": 0,
                 "iowait": 0, "irq": 0, "softirq": 0, "steal": 0 } ]
  },
  "memory": { "total_kb": 0, "free_kb": 0, "available_kb": 0,
              "buffers_kb": 0, "cached_kb": 0,
              "swap_total_kb": 0, "swap_free_kb": 0 },
  "network": { "interfaces": [ { "name": "eth0", "rx_bytes": 0,
                                 "rx_packets": 0, "tx_bytes": 0,
                                 "tx_packets": 0 } ] },
  "load": { "load1": 0, "load5": 0, "load15": 0, "uptime_seconds": 0 }
}
```

## Хранение

Сервер разворачивает снапшот в плоские временные ряды и пишет их в таблицу
`metrics_samples`:

| Колонка | Тип                | Описание                     |
|---------|--------------------|------------------------------|
| `id`    | `BIGSERIAL`        | Первичный ключ               |
| `ts`    | `TIMESTAMPTZ`      | Время записи (`now()`)       |
| `host`  | `TEXT`             | IP хоста-агента              |
| `metric`| `TEXT`             | Имя метрики                  |
| `value` | `DOUBLE PRECISION` | Значение                     |
| `labels`| `JSONB`            | Метки (например, `{"iface":"eth0"}`) |

Имена метрик:

- `cpu_<field>` — CPU суммарно (`cpu_user`, `cpu_system`, …);
- `cpu_core_<field>` — CPU по ядрам, с меткой `core`;
- `memory_<field>` — память (`memory_available_kb`, …);
- `network_<field>` — сеть, с меткой `iface`;
- `load1`, `load5`, `load15`, `uptime_seconds` — load average и uptime.

## Визуализация

Grafana автоматически подключается к PostgreSQL и получает дашборд
«daemon-agent metrics» с панелями: CPU user, доступная память, сетевой трафик
по интерфейсам и load average. Дашборд обновляется каждые 30 секунд.

## Развёртывание агента как сервиса (systemd)

В `deploy/daemon-agent.service` приведён юнит для запуска агента. Разместите
бинарник в `/usr/local/bin/daemon-agent`, а конфиг — в
`/etc/daemon-agent/agent.conf`, затем:

```bash
sudo systemctl enable --now daemon-agent
```
