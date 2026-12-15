---
lang: ru-RU
papersize: a4
fontsize: 12pt
linestretch: 1.25
geometry:
  - top=20mm
  - bottom=20mm
  - left=30mm
  - right=15mm
mainfont: DejaVu Serif
sansfont: DejaVu Sans
monofont: DejaVu Sans Mono
header-includes:
  - \usepackage{float}
  - \usepackage{longtable}
  - \usepackage{booktabs}
  - \usepackage{array}
  - \usepackage{fancyhdr}
  - \pagestyle{fancy}
  - \fancyhf{}
  - \fancyfoot[C]{\thepage}
  - \renewcommand{\headrulewidth}{0pt}
---

\thispagestyle{empty}

\begin{center}
Министерство науки и высшего образования Российской Федерации \\
Федеральное государственное автономное образовательное учреждение высшего образования \\
\textbf{«МОСКОВСКИЙ АВИАЦИОННЫЙ ИНСТИТУТ \\
(национальный исследовательский университет)» (МАИ)}

\vspace{1.2cm}

Институт № 3 «Системы управления, информатика и электроэнергетика» \\
Кафедра 307 «Цифровые технологии и информационные системы»

\vspace{2.8cm}

\textbf{\Large ОТЧЁТ ПО ЛАБОРАТОРНОЙ РАБОТЕ} \\
\vspace{0.4cm}
\textbf{\Large «ПРОГРАММА И МЕТОДИКА ИСПЫТАНИЙ»}

\vspace{0.5cm}

По дисциплине: Проектирование и тестирование систем реального времени \\
Объект испытаний: программный модуль циклического обмена данными \texttt{sod\_raw}
\end{center}

\vspace{3.2cm}

\noindent
\begin{tabular}{p{6.5cm} p{4.2cm} p{5.0cm}}
\textbf{Отчёт подготовила:} & & \\
студентка группы М3О-314БВ-24 & \hrulefill & С.В. Урина \\
& \footnotesize\centering (подпись, дата) & \\[0.8cm]
\textbf{Отчёт подготовил:} & & \\
студент группы М3О-314БВ-24 & \hrulefill & И.А. Ковалев \\
& \footnotesize\centering (подпись, дата) & \\[0.8cm]
\textbf{Отчёт принял:} & & \\
ст. преподаватель каф. 307 & \hrulefill & А.Н. Максимов \\
& \footnotesize\centering (подпись, дата) & \\
\end{tabular}

\vfill

\begin{center}
Москва, 2026
\end{center}

\newpage
\tableofcontents
\newpage

# 1. Цель испытаний

Целью испытаний является проверка работоспособности, отказоустойчивости и детерминизма временных характеристик программного обеспечения \texttt{sod\_raw} для макетирования высокоскоростной системы управления шестиключевым прокатным станом при циклическом обмене данными между узлами кластера (3 рабочих станции / контроллера) по канальному уровню Ethernet (Raw L2 \texttt{AF\_PACKET}, протоколы \texttt{SOD2} и \texttt{SODH}).

В ходе испытаний проверяется выполнение следующих требований технического задания:

* корректность автоматического обнаружения активных узлов кластера (Discovery, EtherType \texttt{0x88B6}) и барьерной синхронизации старта обмена;
* корректность фрагментации, передачи, приёма и сборки управляющих пакетов данных (Data, EtherType \texttt{0x88B5}) объёмом от 1 до 50 КБ (с запасом валидации до 100 КБ) без потерь и зависаний;
* непрерывное выполнение цикла обмена до ручной остановки оператором по сигналу \texttt{SIGINT} без аварийного завершения и утечек памяти, с гарантированным восстановлением параметров ядра Linux скриптом \texttt{run\_rt.sh};
* соответствие фактического времени полного цикла обмена целевому диапазону 100–200 мкс (критерий успешной приёмки — среднее время цикла не более 200 мкс);
* корректность работы встроенного модуля замеров времени, формирования гистограмм распределения задержек и экспорта результатов в формат CSV.

# 2. Типы испытаний

Для подтверждения соответствия программного обеспечения требованиям ТЗ проводятся четыре вида испытаний, представленные в таблице 1.

| Тест | ID теста | Что тестирует | Требования (ТЗ) |
| :--- | :---: | :--- | :--- |
| Функциональный тест обмена, обнаружения и остановки | **TC-01** | Обнаружение соседей по L2-маякам (\texttt{0x88B6}), барьерный старт, обмен пакетами (\texttt{0x88B5}), непрерывный цикл и остановка по \texttt{SIGINT} с откатом настроек ядра | Обмен пакетами 1–50 КБ; непрерывная работа без сбоев; корректное завершение и восстановление ОС |
| Тест производительности и детерминизма цикла (RT) | **TC-02** | Замер длительности полного цикла (передача + приём в окне \texttt{ppoll}) при \texttt{SCHED\_FIFO}, \texttt{mlockall}, привязке к ядру CPU и тюнинге ядра в \texttt{run\_rt.sh}; экспорт замеров в CSV | Целевое время цикла 100–200 мкс (порог приёмки $\le 200$ мкс); фиксация статистики и гистограммы |
| Тест граничных и некорректных объёмов данных | **TC-03** | Работа системы на минимальном (1 КБ), базовом (10 КБ), максимальном по ТЗ (50 КБ) и предельном (100 КБ) размере пакета, а также отклонение невалидных параметров | Поддержка диапазона пакетов 1–50 КБ без потери данных; защита от некорректных настроек конфигурации |
| Нагрузочный тест кластера и отказоустойчивости | **TC-04** | Одновременный обмен данными между 3 узлами по Ethernet, отключение и повторное подключение одного из узлов во время обмена | Масштабируемость на несколько контроллеров; устойчивость к потере и восстановлению связи |

: Сводный перечень видов испытаний

\newpage

# 3. Методика испытаний

Испытания проводятся на стенде из трёх персональных компьютеров под управлением ОС Linux, объединённых коммутатором Gigabit Ethernet. На каждом узле размещаются исходный код \texttt{sod\_raw.c} и скрипт подготовки ядра и запуска \texttt{run\_rt.sh}.

Перед началом испытаний на каждом ПК выполняется однократная сборка исполняемого файла и выдача прав на запуск:

```bash
chmod +x run_rt.sh
./run_rt.sh --rebuild --help
```

## 3.1. Тест 1 (TC-01): Функциональный тест обмена, обнаружения и непрерывной работы

**Цель теста:** подтвердить корректность автоматического обнаружения всех трёх узлов кластера, барьерной синхронизации старта, обмена фрагментированными L2-кадрами и корректного завершения по сигналу оператору.

| № шага | Что делаем | Что ожидаем |
| :---: | :--- | :--- |
| 1 | На ПК 1, ПК 2 и ПК 3 запускаем узел на 5000 циклов с базовым объёмом пакета 2048 Б: \newline \texttt{./run\_rt.sh --node-id <1..3> --expected-nodes 3 --iface eth0 --payload 2048 --max-cycles 5000} | Скрипт запрашивает права \texttt{sudo}, применяет RT-настройки ядра. Узлы выводят \texttt{WAIT: waiting for 2 other device(s)...}, после запуска всех трёх ПК выводят \texttt{All expected devices detected. Exchange starting.} |
| 2 | Дожидаемся автоматического завершения 5000 циклов на всех трёх ПК. | Программа завершается с кодом \texttt{0}. В выводе присутствует строка \texttt{Run finished: 5000 cycles}, в списке \texttt{Connected devices} отображаются два соседних узла и их MAC-адреса. |
| 3 | Проверяем вывод скрипта \texttt{run\_rt.sh} после остановки бинарного файла. | Выводится сообщение \texttt{[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.} |
| 4 | Запускаем узлы в бесконечном режиме (\texttt{--max-cycles 0}): \newline \texttt{./run\_rt.sh --node-id <1..3> --expected-nodes 3 --iface eth0 --max-cycles 0} | Обмен выполняется непрерывно без ошибок и аварийных завершений на протяжении не менее 30 секунд. |
| 5 | Нажимаем комбинацию клавиш \texttt{Ctrl+C} (сигнал \texttt{SIGINT}) на каждом узле. | Цикл корректно прерывается, выводятся итоговая гистограмма и журнал подключений, после чего срабатывает \texttt{[RESTORE]}. |

: Методика проведения функционального теста TC-01

## 3.2. Тест 2 (TC-02): Тест производительности, времени цикла и выгрузки CSV

**Цель теста:** измерить фактическую длительность полного цикла обмена в режиме реального времени (\texttt{SCHED\_FIFO}, привязка к выделенному ядру CPU, блокировка памяти \texttt{mlockall}, отключение SMT и глубоких C-states) и проверить соблюдение порога $\le 200$ мкс.

| № шага | Что делаем | Что ожидаем |
| :---: | :--- | :--- |
| 1 | На каждом из 3 ПК запускаем длительный прогон на 250 000 циклов с периодом 500 мкс, окном приёма 120 мкс и сохранением каждого замера в CSV: \newline \texttt{./run\_rt.sh --node-id <1..3> --expected-nodes 3 --iface eth0 --period-us 500 --timeout-us 120 --max-cycles 250000 --cpu 2 --csv node<1..3>.csv} | Все 3 узла синхронно стартуют обмен и выполняют 250 000 циклов (~125 секунд) без пропусков и зависаний. |
| 2 | Анализируем сводную строку статистики \texttt{Average ALL} в итоговом отчёте каждого узла. | Среднее время полного цикла составляет \texttt{Average ALL <= 200.0 us} (целевой диапазон 100–200 мкс), количество выбросов \texttt{>200 us} минимально. |
| 3 | Проверяем сформированные файлы \texttt{node<1..3>.csv} и \texttt{node<1..3>.csv.hist.csv}. | В файле \texttt{node<1..3>.csv} содержится ровно 250 000 строк замеров (\texttt{cycle,latency\_us,complete\_peers}), в большинстве циклов \texttt{complete\_peers = 2}. |
| 4 | Строим гистограмму распределения задержек по данным \texttt{node<1..3>.csv}. | Основной пик распределения находится в интервале до 200 мкс; визуальная гистограмма совпадает с консольной таблицей. |

: Методика проведения теста производительности TC-02

## 3.3. Тест 3 (TC-03): Тест граничных и некорректных объёмов данных

**Цель теста:** подтвердить корректность фрагментации и сборки сообщений на границах допустимого диапазона размеров полезной нагрузки (1 КБ, 10 КБ, 50 КБ, 100 КБ), а также проверить защиту программы от невалидных входных параметров.

| № шага | Что делаем | Что ожидаем |
| :---: | :--- | :--- |
| 1 | Выполняем негативные проверки валидатора конфигурации: \newline \texttt{./sod\_raw --payload 512} \newline \texttt{./sod\_raw --payload 150000} \newline \texttt{./sod\_raw --chunk 2000} | Программа отклоняет некорректные значения до открытия сокетов, выводит диагностическое сообщение \texttt{ERROR: ...} и завершается с ненулевым кодом возврата. |
| 2 | Запускаем обмен на 3 ПК с минимальным размером пакета по ТЗ — **1 КБ** (\texttt{--payload 1024 --chunk 1400 --max-cycles 3000}). | Успешное выполнение 3000 циклов без потерь данных, \texttt{Average ALL <= 200.0 us}. |
| 3 | Запускаем обмен на 3 ПК с базовым размером пакета — **10 КБ** (\texttt{--payload 10240 --chunk 1400 --max-cycles 3000}). | Пакет корректно разбивается на 8 L2-фрагментов и собирается на приёмной стороне без ошибок. |
| 4 | Запускаем обмен на 3 ПК с максимальным размером по ТЗ — **50 КБ** (\texttt{--payload 51200 --chunk 1400 --period-us 2000 --timeout-us 1000 --max-cycles 3000}). | Успешное выполнение 3000 циклов (37 фрагментов на сообщение) без зависаний и потерь кадров. |
| 5 | Запускаем обмен с предельным поддерживаемым размером — **100 КБ** (\texttt{--payload 102400 --chunk 1400 --period-us 2000 --timeout-us 1000 --max-cycles 3000}). | Подтверждён запас прочности программы на верхней границе диапазона (74 фрагмента на сообщение). |

: Методика проведения теста граничных значений TC-03

## 3.4. Тест 4 (TC-04): Нагрузочный тест кластера и отказоустойчивости топологии

**Цель теста:** проверить устойчивость работы кластера из 3 узлов при обрыве связи с одним из контроллеров и его последующем повторном подключении без перезапуска остальных узлов.

| № шага | Что делаем | Что ожидаем |
| :---: | :--- | :--- |
| 1 | Запускаем ПК 1 на 60 000 циклов (\texttt{--max-cycles 60000}), а ПК 2 и ПК 3 — в бесконечном режиме (\texttt{--max-cycles 0}) с параметром \texttt{--expected-nodes 3}. | Все 3 узла обнаруживают друг друга и начинают циклический обмен данными. |
| 2 | Через 5 секунд работы прерываем работу ПК 3 нажатием \texttt{Ctrl+C} (имитация отказа контроллера / обрыва линии). | ПК 1 и ПК 2 не зависают и продолжают циклический обмен между собой. Через 1500 мс (\texttt{peer\_timeout\_ms}) ПК 3 исключается из списка активных соседей. |
| 3 | Спустя 3–5 секунд повторно запускаем \texttt{run\_rt.sh} на ПК 3 с теми же параметрами. | ПК 3 автоматически обнаруживается по маякам \texttt{SODH} и возвращается в общий цикл обмена без перезапуска ПК 1 и ПК 2. |
| 4 | Дожидаемся завершения 60 000 циклов на ПК 1 и проверяем блок \texttt{Connection log}. | В журнале зафиксированы события подключения и отключения с номерами циклов: \newline \texttt{Node 3 disconnected after <N> cycles} \newline \texttt{Node 3 connected after <M> cycles} |

: Методика проведения теста отказоустойчивости TC-04

# 4. Автоматизация сборки отчёта (Markdown + Pandoc)

Исходный текст настоящего документа хранится в файле \texttt{pmi.md}. Для автоматической генерации итогового PDF-документа используется утилита \texttt{pandoc} с движком \texttt{xelatex}, обеспечивающим корректную поддержку кириллических шрифтов, оформление титульного листа по стандарту МАИ, автоматическое оглавление и вёрстку таблиц.

Листинг скрипта сборки \texttt{build\_pmi.sh}:

```bash
#!/usr/bin/env bash
set -euo pipefail

INPUT_MD="${1:-pmi.md}"
OUTPUT_PDF="${2:-pmi.pdf}"

if ! command -v pandoc >/dev/null 2>&1; then
    echo "Ошибка: pandoc не установлен. Установите: sudo apt install pandoc texlive-xetex texlive-lang-cyrillic fonts-dejavu" >&2
    exit 1
fi

pandoc "$INPUT_MD" \
    -o "$OUTPUT_PDF" \
    --from=markdown+pipe_tables+grid_tables+table_captions+raw_tex \
    --pdf-engine=xelatex \
    --highlight-style=tango \
    -V colorlinks=true \
    -V linkcolor=black \
    -V urlcolor=blue

echo "Готово: документ сформирован -> $OUTPUT_PDF"
```

Для формирования PDF-файла необходимо выполнить в терминале:

```bash
chmod +x build_pmi.sh
./build_pmi.sh
```

---

## 5. Автоматически собранные результаты испытаний

- **Дата и время:** 2026-12-15 20:29:16
- **Параметры запуска:** iface=`enp1s0f0`, node_id=`1`, expected_nodes=`3`, cpu=`2`

### Лог: `tc01_continuous_sigint.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:8:Run finished: 5381 cycles. Final histogram (last window):
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:9:Average ALL: 123.4 us | samples: 1000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:8:Run finished: 5381 cycles. Final histogram (last window):
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:9:Average ALL: 123.4 us | samples: 1000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_continuous_sigint.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc01_functional.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:8:Run finished: 5000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:9:Average ALL: 123.4 us | samples: 5000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:8:Run finished: 5000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:9:Average ALL: 123.4 us | samples: 5000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc01_functional.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc02_performance.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:8:Run finished: 50000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:9:Average ALL: 123.3 us | samples: 50000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=2048 bytes chunk=1200
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:8:Run finished: 50000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:9:Average ALL: 123.3 us | samples: 50000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc02_performance.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc03_payload_100kb.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=102400 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:9:Average ALL: 2381.3 us | samples: 3000 | >200 us: 3000 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=102400 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:9:Average ALL: 2381.3 us | samples: 3000 | >200 us: 3000 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_100kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc03_payload_10kb.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=10240 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:9:Average ALL: 153.4 us | samples: 3000 | >200 us: 1 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=10240 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:9:Average ALL: 153.4 us | samples: 3000 | >200 us: 1 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_10kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc03_payload_1kb.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=1024 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:9:Average ALL: 153.4 us | samples: 3000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=1024 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:9:Average ALL: 153.4 us | samples: 3000 | >200 us: 0 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_1kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

### Лог: `tc03_payload_50kb.log`

```text
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=51200 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:9:Average ALL: 1003.5 us | samples: 3000 | >200 us: 3000 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:1:[RT-TUNE] Применение оптимизаций ядра Linux (целевое ядро CPU=2)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:2:SOD raw-ethernet node=1 iface=enp1s0f0 dest=03:00:00:00:00:01 ethertype=0x88b5 payload=51200 bytes chunk=1400
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:3:WAIT: waiting for 2 other device(s)...
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:4:All expected devices detected. Exchange starting.
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:8:Run finished: 3000 cycles. Final histogram (all measured cycles):
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:9:Average ALL: 1003.5 us | samples: 3000 | >200 us: 3000 | threshold: 200 us
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:33:  Node 2 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:34:  Node 3 connected at cycle 0
/home/user/lab_UK/fin/lo2/test_logs/tc03_payload_50kb.log:35:[RESTORE] Все параметры ядра, SMT и энергосбережения возвращены в исходное состояние.
```

