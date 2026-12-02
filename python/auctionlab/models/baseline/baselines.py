"""Baseline models: Zero-Drift, Linear Regression, Logistic Regression."""

from __future__ import annotations

import numpy as np
from sklearn.ensemble import HistGradientBoostingRegressor
from sklearn.linear_model import LogisticRegression, Ridge
from sklearn.preprocessing import StandardScaler


class ZeroDriftBaseline:
    """Explicit zero-drift baseline."""

    def fit(self, X: np.ndarray, y_ticks: np.ndarray) -> ZeroDriftBaseline:
        return self

    def predict(self, X: np.ndarray) -> np.ndarray:
        return np.zeros(X.shape[0], dtype=np.float32)


class LastObservedDriftBaseline:
    """Predicts the last observed indicative_change_ticks at cutoff."""

    def __init__(self, drift_feature_idx: int = 3) -> None:
        self.drift_feature_idx = drift_feature_idx

    def fit(self, X: np.ndarray, y_ticks: np.ndarray) -> LastObservedDriftBaseline:
        return self

    def predict(self, X: np.ndarray) -> np.ndarray:
        return X[:, self.drift_feature_idx].astype(np.float32)


class LinearDriftBaseline:
    """Ridge regression baseline with train-only StandardScaler."""

    def __init__(self, alpha: float = 1.0) -> None:
        self.scaler = StandardScaler()
        self.model = Ridge(alpha=alpha)

    def fit(self, X: np.ndarray, y_ticks: np.ndarray) -> LinearDriftBaseline:
        Xs = self.scaler.fit_transform(X)
        self.model.fit(Xs, y_ticks)
        return self

    def predict(self, X: np.ndarray) -> np.ndarray:
        Xs = self.scaler.transform(X)
        return self.model.predict(Xs).astype(np.float32)


class LogisticDirectionBaseline:
    """Logistic regression baseline for direction (+1/-1/0)."""

    def __init__(self) -> None:
        self.scaler = StandardScaler()
        self.model = LogisticRegression(max_iter=500)

    def fit(self, X: np.ndarray, y_dir: np.ndarray) -> LogisticDirectionBaseline:
        Xs = self.scaler.fit_transform(X)
        self.model.fit(Xs, y_dir)
        return self

    def predict_proba(self, X: np.ndarray) -> np.ndarray:
        Xs = self.scaler.transform(X)
        return self.model.predict_proba(Xs)


class GradientBoostingDriftBaseline:
    """Histogram gradient-boosting baseline with train-only StandardScaler."""

    def __init__(self, random_state: int = 42) -> None:
        self.scaler = StandardScaler()
        self.model = HistGradientBoostingRegressor(max_iter=100, random_state=random_state)

    def fit(self, X: np.ndarray, y_ticks: np.ndarray) -> GradientBoostingDriftBaseline:
        Xs = self.scaler.fit_transform(X)
        self.model.fit(Xs, y_ticks)
        return self

    def predict(self, X: np.ndarray) -> np.ndarray:
        Xs = self.scaler.transform(X)
        return self.model.predict(Xs).astype(np.float32)
