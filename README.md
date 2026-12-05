# daemon-agent

Распределённый сервис сбора, агрегации и визуализации инфраструктурных метрик
и сетевых логов.

Лёгкий C++‑агент (daemon) собирает системные метрики и парсит сетевые логи на
хосте, отправляя их по HTTP на центральный сервер. Сервер принимает данные,
раскладывает метрики в набор временных рядов, сохраняет всё в PostgreSQL и
поддерживает минутные агрегаты. Визуализация выполняется в Grafana, которая
читает ту же базу данных.

## Возможности

- Лёгковесный агент‑демон на C++17 с асинхронным вводом‑выводом (Boost.Asio).
- Сбор метрик из `/proc`: CPU (суммарно и по ядрам), память, сетевые интерфейсы,
  load average и uptime.
- Сбор сетевых логов: агент читает (tail) лог‑файл и парсит строки
  высокопроизводительным парсером на `std::string_view`, минимизирующим
  аллокации памяти.
- Отправка метрик и логов на сервер по HTTP с настраиваемым интервалом.
- Серверный приём и сохранение временных рядов метрик и сетевых логов
  в PostgreSQL.
- Серверная агрегация: минутные rollup‑таблицы метрик и логов, обновляемые
  в той же транзакции, что и «сырые» данные.
- Готовый стек визуализации: PostgreSQL + Grafana через `docker-compose`
  с автоматическим провижинингом датасорса и дашборда.

## Архитектура

```
┌────────────┐  HTTP POST /api/v1/metrics   ┌──────────────────┐  INSERT   ┌────────────┐
│ daemon-    │ ───────────────────────────► │ daemon-agent-    │ ────────► │ PostgreSQL │
│ agent      │  HTTP POST /api/v1/logs      │ server           │           │            │
│ (сборщик)  │ ───────────────────────────► │ (HTTP/приём/БД)  │           └─────┬──────┘
└────────────┘   JSON                        └──────────────────┘                 │ SELECT
                                                                           ┌──────▼──────┐
                                                                           │  Grafana    │
                                                                           └─────────────┘
```

- **agent** — собирает метрики из `/proc` и читает новые строки лог‑файла,
  затем раз в `interval_seconds` отправляет JSON на сервер.
- **server** — асинхронный HTTP/1.1 сервер; принимает `POST /api/v1/metrics`
  и `POST /api/v1/logs`, разбирает JSON, сохраняет данные в PostgreSQL и
  обновляет минутные агрегаты.
- **common** — общий header‑only код: структуры метрик, JSON‑сериализация
  метрик и логов, парсер логов, константы версии.

## Стек и зависимости

- C++17, CMake ≥ 3.16
- Boost.Asio (`libboost-all-dev`)
- OpenSSL (`libssl-dev`) — для TLS
- PostgreSQL и libpqxx (`libpqxx-dev`) — только для сервера
- Docker и Docker Compose — для стека БД и Grafana

Системные зависимости устанавливаются пакетами:

```bash
sudo apt install libboost-all-dev libpqxx-dev libssl-dev
```

## Структура репозитория

```
.
├── CMakeLists.txt          # корневая сборка
├── common/                 # общий header-only код
│   └── include/common/     # метрики, JSON метрик и логов, парсер логов
├── agent/                  # агент-сборщик
│   └── src/
│       ├── app/            # цикл демона
│       ├── collector/      # чтение /proc, сбор метрик, tail логов
│       ├── config/         # загрузка конфигурации
│       └── transport/      # асинхронный HTTP-клиент
├── server/                 # центральный сервер
│   └── src/
│       ├── http/           # HTTP-сервер
│       ├── json/           # минимальный JSON-парсер
│       ├── ingest/         # разбор метрик и логов
│       └── db/             # запись в PostgreSQL (libpqxx)
├── tests/                  # юнит-тесты (CTest)
├── deploy/                 # развёртывание
│   ├── docker-compose.yml  # PostgreSQL + Grafana
│   ├── initdb/             # SQL-схема
│   ├── grafana/            # провижининг датасорса и дашборда
│   ├── agent.conf          # пример конфигурации агента
│   └── daemon-agent.service# systemd-юнит агента
└── .sourcecraft/           # конфигурация CI (build-and-test)
```

## Сборка

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

В результате собираются два исполняемых файла:

- `build/agent/daemon-agent` — агент;
- `build/server/daemon-agent-server` — сервер.

Юнит-тесты парсеров и разворачивания метрик запускаются через CTest:

```bash
ctest --test-dir build --output-on-failure
```

## Запуск

### 1. База данных и Grafana

Пароли обязательны и задаются через переменные окружения (или файл `.env` в
каталоге `deploy`):

```bash
cd deploy
export POSTGRES_PASSWORD='<пароль БД>'
export GF_ADMIN_PASSWORD='<пароль администратора Grafana>'
docker compose up -d
```

После старта:

- PostgreSQL — `127.0.0.1:5432` (БД `metrics`, пользователь `daemon_agent`);
- Grafana — <http://127.0.0.1:3000> (пользователь `admin`, пароль из
  `GF_ADMIN_PASSWORD`).

Схема таблиц создаётся автоматически из `deploy/initdb/01_schema.sql`, а
датасорс и дашборд — из `deploy/grafana/provisioning/`.

### 2. Сервер

```bash
PGPASSWORD='<пароль БД>' DAEMON_AGENT_TOKEN='<общий токен>' \
    ./build/server/daemon-agent-server \
    --address 0.0.0.0 \
    --port 8080 \
    --db-connection "host=127.0.0.1 port=5432 dbname=metrics user=daemon_agent"
```

Строка подключения не содержит пароля: он читается libpq из переменной
`PGPASSWORD`. При прослушивании не‑loopback‑адреса сервер требует задать
`DAEMON_AGENT_TOKEN` (иначе откажется стартовать). Сервер при старте
подключается к PostgreSQL и создаёт схему, если её ещё нет.

### 3. Агент

```bash
./build/agent/daemon-agent --config deploy/agent.conf
```

## Конфигурация

### Агент (`agent.conf`)

Формат `key = value`; строки, начинающиеся с `#`, игнорируются.

| Ключ               | По умолчанию       | Описание                                       |
|--------------------|--------------------|------------------------------------------------|
| `server_host`      | `127.0.0.1`        | Адрес центрального сервера                     |
| `server_port`      | `8080`             | Порт сервера                                   |
| `metrics_path`     | `/api/v1/metrics`  | Эндпоинт приёма метрик                         |
| `logs_path`        | `/api/v1/logs`     | Эндпоинт приёма логов                          |
| `interval_seconds` | `5`                | Интервал сбора и отправки, в секундах          |
| `log_path`         | *(пусто)*          | Путь к лог-файлу; пусто отключает сбор логов   |
| `host_id`          | *(пусто)*          | Идентификатор хоста (заголовок `X-Daemon-Agent-Host`); пусто — системное имя хоста |
| `auth_token`       | *(пусто)*          | Токен для заголовка Authorization              |
| `tls`              | `false`            | Использовать TLS (HTTPS)                        |
| `tls_ca`           | *(пусто)*          | PEM-файл с CA-сертификатом для проверки сервера |

### Сервер (аргументы командной строки)

| Аргумент          | По умолчанию                     | Описание                          |
|-------------------|----------------------------------|-----------------------------------|
| `--address`       | `0.0.0.0`                        | Адрес прослушивания               |
| `--port`          | `8080`                           | Порт прослушивания                |
| `--db-connection` | строка подключения к `localhost` | libpq‑строка подключения к БД     |
| `--tls-cert`      | *(пусто)*                        | PEM-сертификат; включает TLS      |
| `--tls-key`       | *(пусто)*                        | PEM-ключ; включает TLS            |
| `--max-body-bytes`| `1048576`                        | Максимальный размер тела запроса  |
| `--timeout-seconds`| `30`                            | Таймаут соединения                |
| `-h`, `--help`    | —                                | Показать справку                  |

### Сервер (переменные окружения)

| Переменная                    | По умолчанию | Описание                                |
|-------------------------------|--------------|-----------------------------------------|
| `DAEMON_AGENT_DB`             | строка к БД  | libpq‑строка подключения (без пароля)   |
| `PGPASSWORD`                  | —            | Пароль к PostgreSQL (читает libpq)      |
| `DAEMON_AGENT_TOKEN`          | *(пусто)*    | Общий токен; пусто — без аутентификации |
| `DAEMON_AGENT_RETENTION_DAYS` | `30`         | Хранение данных в днях (`0` — отключено)|

## Безопасность

- **Аутентификация**: если задан `DAEMON_AGENT_TOKEN`, сервер требует заголовок
  `Authorization: Bearer <token>`; иначе возвращает `401`. При прослушивании
  не‑loopback‑адреса токен обязателен — без него сервер не стартует.
- **TLS**: сервер включает HTTPS при заданных `--tls-cert`/`--tls-key`; агент
  подключается по TLS при `tls = true` и всегда проверяет цепочку сертификата и
  имя хоста.
- **Лимиты**: размер заголовков и тела запроса ограничен (защита от
  переполнения памяти), на соединение и на TLS‑handshake навешан таймаут
  (защита от slowloris), ограничены число одновременных соединений и размер
  батчей метрик/логов.
- **Учётные данные**: не хранятся в коде — берутся из окружения
  (`DAEMON_AGENT_DB`, `PGPASSWORD`, переменные `docker compose`).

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

## Формат логов

Агент парсит строки лог‑файла вида:

```
2026-12-05T10:15:30Z INFO  [net] 10.0.0.1:443 -> 10.0.0.2:51234 200 1024
```

и отправляет массив записей:

```json
[
  { "timestamp": "2026-12-05T10:15:30Z", "level": "INFO", "component": "net",
    "source": "10.0.0.1:443", "destination": "10.0.0.2:51234",
    "status": "200", "bytes": 1024 }
]
```

## Хранение

### Метрики

Сервер разворачивает снапшот в плоские временные ряды и пишет их в таблицу
`metrics_samples`:

| Колонка  | Тип                | Описание                              |
|----------|--------------------|---------------------------------------|
| `id`     | `BIGSERIAL`        | Первичный ключ                        |
| `ts`     | `TIMESTAMPTZ`      | Время записи (`now()`)                |
| `host`   | `TEXT`             | Идентификатор хоста-агента (`host_id` или IP) |
| `metric` | `TEXT`             | Имя метрики                           |
| `value`  | `DOUBLE PRECISION` | Значение                              |
| `labels` | `JSONB`            | Метки (например, `{"iface":"eth0"}`)  |

Имена метрик:

- `cpu_<field>` — CPU суммарно (`cpu_user`, `cpu_system`, …);
- `cpu_core_<field>` — CPU по ядрам, с меткой `core`;
- `memory_<field>` — память (`memory_available_kb`, …);
- `network_<field>` — сеть, с меткой `iface`;
- `load1`, `load5`, `load15`, `uptime_seconds` — load average и uptime.

### Логи

Сетевые логи сохраняются в таблицу `network_logs` (`ts`, `host`, `log_time`,
`level`, `component`, `source`, `destination`, `status`, `bytes`).

## Агрегация

Сервер поддерживает минутные агрегаты, обновляя их в той же транзакции, что и
«сырые» данные:

- `metrics_rollup_1m` — по метрике/хосту/меткам: `sample_count`, `value_sum`,
  `value_min`, `value_max` (среднее вычисляется как `value_sum / sample_count`);
- `network_logs_rollup_1m` — по уровню/хосту: `log_count`, `total_bytes`.

## Визуализация

Grafana автоматически подключается к PostgreSQL и получает дашборд
«daemon-agent metrics» с панелями: CPU user, доступная память, сетевой трафик
по интерфейсам, load average, средний CPU из минутного rollup и объём сетевых
логов по уровням. Дашборд обновляется каждые 10 секунд.

## Развёртывание агента как сервиса (systemd)

В `deploy/daemon-agent.service` приведён юнит для запуска агента. Разместите
бинарник в `/usr/local/bin/daemon-agent`, а конфиг — в
`/etc/daemon-agent/agent.conf`, затем:

```bash
sudo systemctl enable --now daemon-agent
```
