"""Browser integration tests against an offline report and its original engine CSVs."""
import argparse
import csv
from decimal import Decimal, InvalidOperation
import io
from pathlib import Path
from tempfile import TemporaryDirectory
from time import monotonic, sleep

from playwright.sync_api import sync_playwright


def read(path):
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f))


def equivalent(a, b):
    if a == b:
        return True
    try:
        return Decimal(a) == Decimal(b)
    except InvalidOperation:
        return False


def check(page, report, research, evidence, dest):
    errors = []
    page.on("pageerror", lambda error: errors.append(str(error)))
    page.set_default_timeout(8000)
    # WebKit offline emulation blocks file: navigation too. Block only external requests.
    page.route("http://**/*", lambda route: route.abort())
    page.route("https://**/*", lambda route: route.abort())
    page.goto(report.resolve().as_uri())
    page.emulate_media(reduced_motion="reduce")
    select = page.select_option
    click = page.click
    last_export = 0.0
    count = 0
    total = 0

    def download(name, expected, button="#export", schema=None):
        nonlocal count, total, last_export
        # Pace genuine file transfers separately from DOM readiness checks.
        sleep(max(0, last_export + 0.55 - monotonic()))
        print(f"Testing {name}", flush=True)
        last_export = monotonic()
        with page.expect_download() as pending:
            click(button)
        file = pending.value
        filename = f"fulcrum-{name}.csv"
        assert file.suggested_filename == filename, (filename, file.suggested_filename)
        path = dest / filename
        file.save_as(path)
        assert not file.failure()
        text = path.read_text(encoding="utf-8")
        assert "\x00" not in text
        reader = csv.DictReader(io.StringIO(text))
        assert reader.fieldnames == list(schema or expected[0]), filename
        actual = list(reader)
        assert len(actual) == len(expected), (filename, len(actual), len(expected))
        for i, (a, b) in enumerate(zip(actual, expected)):
            assert list(a) == list(b)
            for key in b:
                assert equivalent(a[key], b[key]), (filename, i, key, a[key], b[key])
        assert filename in page.inner_text("#exportStatus")
        if count == 0:
            click("#exportNotice button:first-of-type")
            assert page.input_value("#csvText") == text
            click("#csvDialog form button")
        click("#exportNotice button:last-child")
        count += 1
        total += len(actual)

    bands = ["0", "10", "30", "off"]
    sessions = [read(research / f"band-{code}.csv") for code in bands]
    for i, band in enumerate(bands):
        click(f"#bands button:nth-child({i+1})")
        download(f"events-{band}", sessions[i])
    selected, reference = sessions[3], sessions[1]
    select("#reference", "1")
    for metric in ["pnl", "drawdown", "stress", "delta"]:
        select("#metric", metric)
        expected = []
        for i, (a, b) in enumerate(zip(selected, reference)):
            assert (a["time_ns"], a["seq"]) == (b["time_ns"], b["seq"])
            diff = Decimal(a[metric]) - Decimal(b[metric])
            expected.append(dict(event_number=str(i+1), time_ns=a["time_ns"], seq=a["seq"],
                                 metric=metric, band="off", reference_band="10",
                                 value=a[metric], reference_value=b[metric], difference=str(diff)))
        click("#widest")
        peak = max(range(len(expected)), key=lambda k: abs(Decimal(expected[k]["difference"])))
        assert page.input_value("#scrub") == str(peak)
        download(f"comparison-off-vs-10-{metric}", expected, "#pairCSV")
    for i, key in enumerate(["drawdown", "stress", "delta"]):
        click(f".milestones button:nth-of-type({i+1})")
        peak = max(range(len(selected)), key=lambda k: abs(Decimal(selected[k][key])))
        assert page.input_value("#scrub") == str(peak)
        assert page.input_value("#metric") == key
    select("#metric", "spot")
    assert page.is_hidden("#pairLine")
    if page.is_visible("#tab1"):
        positions = read(evidence / "positions.csv")
        for index, event in enumerate(dict.fromkeys(r["event"] for r in positions)):
            if index % 8 == 0:
                page.reload()
                click("#tab1")
            select("#portfolioTime", str(index))
            download(f"holdings-event-{event}", [p for p in positions if p["event"] == event])
        page.reload()
        click("#tab2")
        quotes = read(evidence / "surface.csv")
        for days in dict.fromkeys(r["days"] for r in quotes):
            page.get_by_role("button", name=days+"d", exact=True).click()
            download(f"surface-{days}d", [q for q in quotes if q["days"] == days])
        page.reload()
        click("#tab3")
        policies = read(evidence / "hedge-summary.csv")
        # The dashboard groups shock scenarios differently from the engine.
        labels = {"normal": "Normal", "volatile": "Volatile", "jump": "Jump",
                  "wide": "Wide spread", "thin": "Thin book", "delayed": "Delayed"}
        assert set(labels) == {p["regime"] for p in policies}
        for regime, label in labels.items():
            page.get_by_role("button", name=label, exact=True).click()
            assert page.input_value("#regime") == regime
            download(f"regime-{regime}", [p for p in policies if p["regime"] == regime])
    for i, code in enumerate(bands):
        if i % 2 == 0:
            page.reload()
            click("#tab4")
        select("#ledgerBand", str(i))
        rows = sessions[i]
        for j, mode in enumerate(["all", "fills", "risk"]):
            click(f"#filters button:nth-child({j+1})")
            expected = rows
            if mode == "fills":
                expected = [r for r in rows if int(r["hedge_qty"]) or int(r["option_qty"])]
            if mode == "risk":
                expected = [r for r in rows if r["rejections"]]
            if len(expected) > 8:
                click("#next")
            assert page.inner_text("#eventSummary strong") == f"{len(expected):,}"
            download(f"ledger-{code}-{mode}", expected, "#download" if i % 2 else "#export", rows[0])
    click("#filters button:first-child")
    click("#next")
    click("#audit tr:first-child button")
    assert page.input_value("#scrub") == "8" and page.is_visible("#page0")
    click("#tab5")
    download("validation", read(research / "validation.csv"))
    for width in [375, 920, 1280]:
        page.set_viewport_size({"width": width, "height": 900})
        for i in range(6):
            if page.is_visible(f"#tab{i}"):
                click(f"#tab{i}")
                assert page.is_visible(f"#page{i}")
                assert page.evaluate("document.documentElement.scrollWidth <= innerWidth"), (width, i)
        click("#theme")
    assert not errors, errors
    print(f"{count} downloads, {total:,} rows checked against engine data, no page errors")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--research", type=Path, default=Path("out/research"))
    parser.add_argument("--evidence", type=Path, default=Path("out/evidence"))
    parser.add_argument("--report", type=Path)
    parser.add_argument("--browser", choices=["webkit", "chromium"], default="chromium")
    args = parser.parse_args()
    with sync_playwright() as playwright, TemporaryDirectory() as folder:
        browser = getattr(playwright, args.browser).launch()
        try:
            check(browser.new_page(accept_downloads=True),
                  args.report or args.research / "Fulcrum.html", args.research, args.evidence, Path(folder))
        finally:
            browser.close()
