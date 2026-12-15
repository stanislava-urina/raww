import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

CSV_PATH = "node1.csv"
CHUNK_SIZE = 200_000

counts_by_sec = {}

for chunk in pd.read_csv(CSV_PATH, usecols=["latency_us"], chunksize=CHUNK_SIZE):
    lat = pd.to_numeric(chunk["latency_us"], errors="coerce").dropna().to_numpy()

    # Округляем до сотых (0.01)
    lat_001 = np.round(lat, 2)

    # Целые секунды для оси X
    whole_sec = np.round(lat_001).astype(int)

    unique_secs, counts = np.unique(whole_sec, return_counts=True)
    for s, c in zip(unique_secs, counts):
        counts_by_sec[int(s)] = counts_by_sec.get(int(s), 0) + int(c)

secs = sorted(counts_by_sec.keys())
vals = [counts_by_sec[s] for s in secs]

plt.figure(figsize=(14, 6))
plt.bar(secs, vals, width=0.8, edgecolor="black", alpha=0.85)
plt.xlabel("Время цикла (целые секунды)")
plt.ylabel("Количество значений (округление до 0.01)")
plt.title("Распределение по целым секундам")
plt.grid(axis="y", linestyle="--", alpha=0.5)
plt.tight_layout()
plt.show()