# Обратная связь по Cloud Native готовности

## Критичные проблемы

### 1. Отсутствие health checks

**Проблема:** Нет эндпоинтов для проверки здоровья приложения. Kubernetes не может определить готовность пода.

**Что добавить:**
- `GET /health/live` - проверка что процесс жив
- `GET /health/ready` - проверка готовности принимать трафик

Без этого невозможны корректные rolling updates.

### 2. Нет graceful shutdown

**Проблема:** Приложение работает в бесконечном цикле без обработки сигналов. При SIGTERM (стандартный сигнал от k8s) соединения обрываются.

**Решение:** Обработать SIGTERM/SIGINT, завершить текущие запросы, корректно закрыть сокеты.

```cpp
#include <csignal>
std::atomic<bool> shutdown_requested{false};

void signal_handler(int) {
    shutdown_requested = true;
}

// в main:
std::signal(SIGTERM, signal_handler);
while (!shutdown_requested) { /* accept */ }
```

### 3. Недостаток observability

#### Логирование
- Логи в произвольном формате, нет structured logging
- Отсутствуют важные метаданные (timestamp, level, request details)
- Рекомендация: JSON формат для удобной обработки в ELK/Loki

#### Метрики
- Нет экспорта метрик для Prometheus
- Невозможно мониторить нагрузку и производительность
- Нужен эндпоинт `/metrics` с базовыми метриками:
  - `http_requests_total`
  - `http_request_duration_seconds`
  - `http_requests_in_flight`

### 4. Однопоточная архитектура

**Проблема:** Один запрос блокирует все остальные. Низкая пропускная способность.

**Варианты решения:**
- Thread pool для обработки запросов
- Event loop с асинхронным I/O
- Несколько процессов с SO_REUSEPORT

### 5. Конфигурация через ENV

**Проблема:** Порт задается только аргументом командной строки. Неудобно для k8s ConfigMap.

**Решение:**
```cpp
const char* port_env = std::getenv("PORT");
int port = port_env ? std::atoi(port_env) : 8080;
```

### 6. Безопасность

- Нет валидации входных данных (overflow при `value * value`)
- Отсутствует rate limiting
- Добавить проверку диапазона значений


## Средний приоритет

- API версионирование (`/v1/compute`)
- CORS headers (если нужен доступ из браузера)
- OpenAPI спецификация для документации

## Приоритеты

**Must have:**
1. Health checks
2. Graceful shutdown
3. Structured logging
4. Конфигурация через ENV

**Should have:**
5. Метрики Prometheus
6. Многопоточность
7. Input validation

**Nice to have:**
8. Distributed tracing
9. API versioning

## Выводы

Приложение функционально работает, но требует доработок для production. Основные проблемы - отсутствие health checks и graceful shutdown, без них невозможна надежная работа в k8s.

Рекомендую начать с пунктов 1-4 из "Must have" - это базовый минимум для production deployment.
