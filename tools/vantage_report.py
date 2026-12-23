"""Package the offline Three.js viewer into the standard research report."""

import base64
from pathlib import Path


def workspace(font):
    root = Path(__file__).resolve().parents[1] / "vantage"
    web = root / "web"
    assets = root / "assets"
    text = (web / "index.html").read_text()
    for k, src in {"APP": "app.js", "RENDER": "render.js", "TAPE": "tape.js"}.items():
        text = text.replace("__" + k + "__", (web / src).read_text())
    text = text.replace(
        "__CSS__", (web / "style.css").read_text().replace("__FONT__", font)
    )
    text = text.replace(
        "__GLB__", base64.b64encode((assets / "desk.glb").read_bytes()).decode()
    )
    text = text.replace("__SEED__", (assets / "sample.ndjson").read_text())
    notices = (
        (assets / "THREE-LICENSE.txt").read_text()
        + "\n"
        + (root.parent / "tools/assets/OFL.txt").read_text()
    )
    text = text.replace(
        "</head>", "<!-- " + notices.replace("--", "- -") + " -->\n</head>"
    )
    return text.replace(
        "__THREE__",
        (assets / "three.min.js").read_text().replace("</script", "<\\/script"),
    )
