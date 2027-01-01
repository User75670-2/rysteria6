// Copyright (C) 2024 Paul Johnson
// Copyright (C) 2024-2025 Maxim Nesterov

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.

// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

const identity_transform = () => [1, 0, 0, 1, 0, 0];

const parse_transform = value => {
    if (!value)
        return identity_transform();
    let matrix = identity_transform();
    for (const match of value.matchAll(/(matrix|rotate)\(([^)]*)\)/g))
    {
        const values = match[2].split(/[ ,]+/).map(Number);
        if (match[1] === 'matrix')
        {
            matrix = multiply_transform(matrix,
                [values[0], values[1], values[2], values[3],
                 values[4], values[5]]);
        }
        else
        {
            const angle = values[0] * Math.PI / 180;
            const cos = Math.cos(angle);
            const sin = Math.sin(angle);
            const cx = values[1] || 0;
            const cy = values[2] || 0;
            matrix = multiply_transform(matrix,
                [cos, sin, -sin, cos,
                 cx - cos * cx + sin * cy,
                 cy - sin * cx - cos * cy]);
        }
    }
    return matrix;
}

const multiply_transform = (left, right) => [
    left[0] * right[0] + left[2] * right[1],
    left[1] * right[0] + left[3] * right[1],
    left[0] * right[2] + left[2] * right[3],
    left[1] * right[2] + left[3] * right[3],
    left[0] * right[4] + left[2] * right[5] + left[4],
    left[1] * right[4] + left[3] * right[5] + left[5]
];

const transform_point = (px, py, transform) => {
    if (!transform)
        return [px, py];
    return [
        transform[0] * px + transform[2] * py + transform[4],
        transform[1] * px + transform[3] * py + transform[5]
    ];
}

const parse_path = (path, x, y, transform = null) => {
    let at = 0;
    const tokens = path.replaceAll(/[A-Za-z]/g, str => ' ' + str + ' ')
                       .replaceAll(",", " ")
                       .replaceAll("-", " -")
                       .split(/\s+/)
                       .filter(x => x);
    let ret_str = 'rr_renderer_begin_path(renderer);\n';
    let curr_op = 'm';
    const bx = x, by = y;
    x = 0;
    y = 0;
    let subpath_x = 0;
    let subpath_y = 0;
    let last_cubic_control_x = 0;
    let last_cubic_control_y = 0;
    let last_quadratic_control_x = 0;
    let last_quadratic_control_y = 0;
    const point = (px, py) => {
        const transformed = transform_point(px, py, transform);
        return [transformed[0] + bx, transformed[1] + by];
    };
    const output_move = (px, py) => {
        const p = point(px, py);
        x = px;
        y = py;
        subpath_x = px;
        subpath_y = py;
        ret_str += `rr_renderer_move_to(renderer, ${p[0].toFixed(2)}, ${p[1].toFixed(2)});\n`;
    };
    const output_line = (px, py) => {
        const p = point(px, py);
        x = px;
        y = py;
        ret_str += `rr_renderer_line_to(renderer, ${p[0].toFixed(2)}, ${p[1].toFixed(2)});\n`;
    };
    const output_cubic = (x1, y1, x2, y2, px, py) => {
        const p1 = point(x1, y1);
        const p2 = point(x2, y2);
        const p = point(px, py);
        last_cubic_control_x = x2;
        last_cubic_control_y = y2;
        x = px;
        y = py;
        ret_str += `rr_renderer_bezier_curve_to(renderer, ${p1[0].toFixed(2)}, ${p1[1].toFixed(2)}, ${p2[0].toFixed(2)}, ${p2[1].toFixed(2)}, ${p[0].toFixed(2)}, ${p[1].toFixed(2)});\n`;
    };
    const output_quadratic = (x1, y1, px, py) => {
        const p1 = point(x1, y1);
        const p = point(px, py);
        last_quadratic_control_x = x1;
        last_quadratic_control_y = y1;
        x = px;
        y = py;
        ret_str += `rr_renderer_quadratic_curve_to(renderer, ${p1[0].toFixed(2)}, ${p1[1].toFixed(2)}, ${p[0].toFixed(2)}, ${p[1].toFixed(2)});\n`;
    };
    const op_parse = _ => {
        switch(curr_op)
        {
            case 'M':
                output_move(parseFloat(tokens[at++]), parseFloat(tokens[at++]));
                curr_op = 'L';
                break;
            case 'L':
            {
                const prev_x = x;
                const prev_y = y;
                const px = parseFloat(tokens[at++]);
                const py = parseFloat(tokens[at++]);
                output_line(px, py);
                if (Math.abs(x - prev_x) > 0.001 || Math.abs(y - prev_y) > 0.001)
                    ;
                break;
            }
            case 'H':
            {
                const prev_x = x;
                const px = parseFloat(tokens[at++]);
                output_line(px, y);
                if (Math.abs(x - prev_x) > 0.001)
                    ;
                break;
            }
            case 'V':
            {
                const prev_y = y;
                const py = parseFloat(tokens[at++]);
                output_line(x, py);
                if (Math.abs(y - prev_y) > 0.001)
                    ;
                break;
            }
            case 'Q':
            {
                const x1 = parseFloat(tokens[at++]);
                const y1 = parseFloat(tokens[at++]);
                const px = parseFloat(tokens[at++]);
                const py = parseFloat(tokens[at++]);
                output_quadratic(x1, y1, px, py);
                break;
            }
            case 'C':
            {
                const x1 = parseFloat(tokens[at++]);
                const y1 = parseFloat(tokens[at++]);
                const x2 = parseFloat(tokens[at++]);
                const y2 = parseFloat(tokens[at++]);
                const px = parseFloat(tokens[at++]);
                const py = parseFloat(tokens[at++]);
                output_cubic(x1, y1, x2, y2, px, py);
                break;
            }
            case 'S':
            {
                const x2 = parseFloat(tokens[at++]);
                const y2 = parseFloat(tokens[at++]);
                const px = parseFloat(tokens[at++]);
                const py = parseFloat(tokens[at++]);
                const x1 = 2 * x - last_cubic_control_x;
                const y1 = 2 * y - last_cubic_control_y;
                output_cubic(x1, y1, x2, y2, px, py);
                break;
            }
            case 'T':
            {
                const px = parseFloat(tokens[at++]);
                const py = parseFloat(tokens[at++]);
                const x1 = 2 * x - last_quadratic_control_x;
                const y1 = 2 * y - last_quadratic_control_y;
                output_quadratic(x1, y1, px, py);
                break;
            }
            case 'm':
                output_move(x + parseFloat(tokens[at++]),
                            y + parseFloat(tokens[at++]));
                curr_op = 'l';
                break;
            case 'l':
            {
                const prev_x = x;
                const prev_y = y;
                output_line(x + parseFloat(tokens[at++]),
                            y + parseFloat(tokens[at++]));
                if (Math.abs(x - prev_x) > 0.001 || Math.abs(y - prev_y) > 0.001)
                    ;
                break;
            }
            case 'h':
            {
                const prev_x = x;
                output_line(x + parseFloat(tokens[at++]), y);
                if (Math.abs(x - prev_x) > 0.001)
                    ;
                break;
            }
            case 'v':
            {
                const prev_y = y;
                output_line(x, y + parseFloat(tokens[at++]));
                if (Math.abs(y - prev_y) > 0.001)
                    ;
                break;
            }
            case 'q':
            {
                const x1 = x + parseFloat(tokens[at++]);
                const y1 = y + parseFloat(tokens[at++]);
                const px = x + parseFloat(tokens[at++]);
                const py = y + parseFloat(tokens[at++]);
                output_quadratic(x1, y1, px, py);
                break;
            }
            case 'c':
            {
                const start_x = x;
                const start_y = y;
                const x1 = start_x + parseFloat(tokens[at++]);
                const y1 = start_y + parseFloat(tokens[at++]);
                const x2 = start_x + parseFloat(tokens[at++]);
                const y2 = start_y + parseFloat(tokens[at++]);
                const px = start_x + parseFloat(tokens[at++]);
                const py = start_y + parseFloat(tokens[at++]);
                output_cubic(x1, y1, x2, y2, px, py);
                break;
            }
            case 's':
            {
                const start_x = x;
                const start_y = y;
                const x2 = start_x + parseFloat(tokens[at++]);
                const y2 = start_y + parseFloat(tokens[at++]);
                const px = start_x + parseFloat(tokens[at++]);
                const py = start_y + parseFloat(tokens[at++]);
                const x1 = 2 * start_x - last_cubic_control_x;
                const y1 = 2 * start_y - last_cubic_control_y;
                output_cubic(x1, y1, x2, y2, px, py);
                break;
            }
            case 't':
            {
                const start_x = x;
                const start_y = y;
                const px = start_x + parseFloat(tokens[at++]);
                const py = start_y + parseFloat(tokens[at++]);
                const x1 = 2 * start_x - last_quadratic_control_x;
                const y1 = 2 * start_y - last_quadratic_control_y;
                output_quadratic(x1, y1, px, py);
                break;
            }
            case 'Z':
            case 'z':
                x = subpath_x;
                y = subpath_y;
                ret_str += `rr_renderer_line_to(renderer, ${point(x, y)[0].toFixed(2)}, ${point(x, y)[1].toFixed(2)});\n`;
                break;
        }
    }
    while (at < tokens.length)
    {
        if (/[A-Za-z]/.test(tokens[at]))
            curr_op = tokens[at++];
        op_parse();
    }
    return ret_str;
}

const parse_svg_node = str => {
    const view_box_match = str.match(/<svg\b[^>]*\bviewBox=["']([^"']+)["']/i);
    const view_box = view_box_match ?
        view_box_match[1].split(/[ ,]+/).map(Number) : [0, 0, 210, 297];
    const shapes = [];
    for (const match of str.matchAll(/<(path|ellipse)\b([^>]*)\/?>/gi))
    {
        const attributes = {};
        for (const attr of match[2].matchAll(/([:\w-]+)="([^"]*)"/g))
            attributes[attr[1]] = { nodeValue: attr[2] };
        const style = parse_style(attributes.style ?
            attributes.style.nodeValue : "");
        shapes.push({
            attributes,
            style,
            transform: attributes.transform ?
                attributes.transform.nodeValue : null,
            type: match[1].toLowerCase()
        });
    }
    return { view_box, shapes };
}

const parse_svg = str => {
    let view_box;
    let shapes;
    if (typeof DOMParser !== 'undefined')
    {
        let doc = new DOMParser().parseFromString(str, 'text/xml');
        const svg = doc.getElementsByTagName('svg')[0];
        view_box = svg.attributes.viewBox.value.split(/[ ,]+/).map(Number);
        shapes = [...doc.getElementsByTagName('path')].map(x => ({
            attributes: x.attributes,
            style: parse_style(x.getAttribute('style')),
            transform: x.getAttribute('transform'),
            type: 'path'
        })).concat([...doc.getElementsByTagName('ellipse')].map(x => ({
            attributes: x.attributes,
            style: parse_style(x.getAttribute('style')),
            transform: x.getAttribute('transform'),
            type: 'ellipse'
        })));
    }
    else
    {
        const parsed = parse_svg_node(str);
        view_box = parsed.view_box;
        shapes = parsed.shapes;
    }
    const offset_x = view_box[0] + view_box[2] / 2;
    const offset_y = view_box[1] + view_box[3] / 2;
    shapes = shapes.filter(x => !x.attributes["clip-rule"] &&
        (!x.attributes["fill-opacity"] ||
         parseFloat(x.attributes["fill-opacity"].nodeValue) !== 0));
    let ret = "";
    for (let x of shapes)
    {
        const attrs = x.attributes;
        const style = x.style;
        const fill = attrs["fill"] ? attrs["fill"].nodeValue :
            style.fill;
        const stroke = attrs["stroke"] ? attrs["stroke"].nodeValue :
            style.stroke;
        const stroke_width = attrs["stroke-width"] ?
            parseFloat(attrs["stroke-width"].nodeValue) :
            parseFloat(style["stroke-width"] || "1");
        const fill_opacity = attrs["fill-opacity"] ?
            parseFloat(attrs["fill-opacity"].nodeValue) :
            parseFloat(style["fill-opacity"] || "1");
        if (fill && fill !== "none")
        {
            ret += `rr_renderer_set_fill(renderer, 0x${((fill_opacity * 255) | 0).toString(16).padStart(2, '0')}${fill.replace(/^#/, '')});\n`;
        }
        if (stroke && stroke !== "none")
        {
            ret += `rr_renderer_set_stroke(renderer, 0xff${stroke.replace(/^#/, '')});\n`;
            ret += `rr_renderer_set_line_width(renderer, ${stroke_width});\n`;
        }
        if (x.type === 'ellipse')
        {
            const cx = parseFloat(attrs["cx"].nodeValue);
            const cy = parseFloat(attrs["cy"].nodeValue);
            const rx = parseFloat(attrs["rx"].nodeValue);
            const ry = parseFloat(attrs["ry"].nodeValue);
            const transform = parse_transform(x.transform);
            const center = transform_point(cx, cy, transform);
            ret += `rr_renderer_begin_path(renderer);\n`;
            ret += `rr_renderer_ellipse(renderer, ${(center[0] - offset_x).toFixed(2)}, ${(center[1] - offset_y).toFixed(2)}, ${rx.toFixed(2)}, ${ry.toFixed(2)});\n`;
        }
        else if (attrs["d"] && /(^|\s)A/i.test(attrs["d"].nodeValue))
        {
            ret += parse_path(attrs["d"].nodeValue, -offset_x, -offset_y,
                              parse_transform(x.transform));
        }
        else
        {
            ret += parse_path(attrs["d"].nodeValue, -offset_x, -offset_y,
                              parse_transform(x.transform));
        }
        if (fill && fill !== "none")
            ret += `rr_renderer_fill(renderer);\n`;
        if (stroke && stroke !== "none")
            ret += `rr_renderer_stroke(renderer);\n`;
    }
    console.log(ret);
}

const parse_style = str => {
    const result = {};
    if (!str)
        return result;
    for (const declaration of str.split(';'))
    {
        const separator = declaration.indexOf(':');
        if (separator === -1)
            continue;
        result[declaration.slice(0, separator).trim()] =
            declaration.slice(separator + 1).trim();
    }
    return result;
}

if (typeof module !== 'undefined')
    module.exports = { parse_svg, parse_path };

if (typeof require !== 'undefined' &&
    typeof module !== 'undefined' &&
    require.main === module)
{
    const fs = require('fs');
    const input = process.argv[2];
    if (!input)
    {
        console.error('Usage: node svg-parser.js <file.svg>');
        process.exit(1);
    }
    parse_svg(fs.readFileSync(input, 'utf8'));
}