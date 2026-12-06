"""Check internal references in the project's AUTOSAR R22-11 models."""

import argparse
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


NAMESPACE = "http://autosar.org/schema/r4.0"
Q = f"{{{NAMESPACE}}}"
SCHEMA_LOCATION = "{http://www.w3.org/2001/XMLSchema-instance}schemaLocation"
SCHEMA = "AUTOSAR_00051.xsd"
CONFIG = Path(__file__).resolve().parents[1] / "config"


def index_elements(element, parent_path, elements):
    name = element.findtext(Q + "SHORT-NAME")
    path = parent_path
    if name is not None:
        path = f"{parent_path}/{name}"
        if path in elements:
            raise ValueError(f"duplicate short-name path {path}")
        elements[path] = element
    for child in element:
        index_elements(child, path, elements)


def check_models(files):
    elements = {}
    roots = []
    for file in files:
        root = ET.parse(file).getroot()
        if root.tag != Q + "AUTOSAR":
            raise ValueError(f"{file} must use the AUTOSAR R4 XML namespace")
        if root.get(SCHEMA_LOCATION, "").split() != [NAMESPACE, SCHEMA]:
            raise ValueError(f"{file} must declare the R22-11 schema {SCHEMA}")
        index_elements(root, "", elements)
        roots.append(root)

    reference_count = 0
    for root in roots:
        for ref in root.iter():
            if not ref.tag.startswith(Q) or not ref.tag.endswith(("-REF", "-TREF")):
                continue
            path = (ref.text or "").strip()
            target = elements.get(path)
            kind = ref.get("DEST")
            if target is None:
                raise ValueError(f"unresolved {ref.tag.removeprefix(Q)} {path!r}")
            if target.tag != Q + str(kind):
                actual = target.tag.removeprefix(Q)
                raise ValueError(f"reference {path} declares DEST={kind!r}, found {actual}")
            reference_count += 1

        for access in root.iter(Q + "AUTOSAR-VARIABLE-IREF"):
            port_path = access.findtext(Q + "PORT-PROTOTYPE-REF", "").strip()
            data_path = access.findtext(Q + "TARGET-DATA-PROTOTYPE-REF", "").strip()
            port = elements.get(port_path)
            if port is None or not data_path:
                raise ValueError("runnable variable access is missing a port or data reference")
            required = port.findtext(Q + "REQUIRED-INTERFACE-TREF")
            provided = port.findtext(Q + "PROVIDED-INTERFACE-TREF")
            if data_path.rpartition("/")[0] != (required or provided or "").strip():
                raise ValueError(f"{data_path} is outside the interface of {port_path}")

    return len(elements), reference_count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", type=Path, nargs="*", help="ARXML files, defaults to config/*.arxml")
    args = parser.parse_args()
    files = args.files or sorted(CONFIG.glob("*.arxml"))
    if not files:
        parser.exit(1, f"No ARXML files found in {CONFIG}\n")

    try:
        elements, references = check_models(files)
    except (ET.ParseError, OSError, ValueError) as error:
        print(f"ARXML check failed: {error}", file=sys.stderr)
        return 1

    print(f"ARXML checks passed: {len(files)} file(s), {elements} named elements, {references} references")
    return 0


if __name__ == "__main__":
    sys.exit(main())
