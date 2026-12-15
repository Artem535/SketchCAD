// ============================================================
// Корпус колонки DL Audio Anaconda 165 Coax, handoff v3.0
// Печатная ориентация: секции открытой стороной вверх,
// баффл плашмя, порты вертикально. Все размеры в мм.
// ============================================================

epsilon = 0.1;
over = 1;                 // запас для булевых вычитаний

outer = 210;              // X: ширина, Y: высота
sec_d = 150;              // Z: глубина одной секции
wall = 12;                // толщина стенки
inner = outer - 2*wall;   // 186

flange_w = 20;            // ширина внутренних полок
flange_t = 15;            // толщина полок на стыке
front_frame = 20;         // рамка под баффл (8 футорок по периметру)
front_open = outer - 2*front_frame; // 170

insert_d = 5.9;           // отверстие под футорку M4 12x6 (PETG, тест!)
insert_h = 12;            // глубина футорки (длина 12 мм)
bolt_d = 4.5;             // винт M4 сквозь ответный фланец
head_d = 8.2;             // углубление под головку M4 (внутр. шестигранник)
head_h = 4.2;             // глубина углубления под головку

port_d = 37;
port_clearance = 0.3;     // свободная посадка порта в отверстие
port_wall = 2;
port_flange_d = 60;       // съёмный фланец порта
port_flange_t = 4;
port_seat_d = 60.5;       // гнездо под фланец порта
port_seat_depth = 4;
port_boss_h = 6;          // внутренний бобышка под футорки 12 мм
port_screw_pitch = 36;    // квадрат 4 винтов M4
port_head_d = 7.5;        // головка M4 с потай/полукругом
port_head_h = 2.5;
port_margin = 35;         // центр порта от внутренней стенки
port_cx = wall + port_margin;        // 47
port_cy = wall + port_margin;
term_cx = outer/2;                   // терминал по центру задней стенки
term_cy = outer/2;
term_seat_d = 76;         // гнездо под круглый терминал 1-727G (корпус 75)
term_seat_depth = 2.5;    // глубина утопления
term_wire_d = 49;         // вырез под корпус терминала (TME CC-215: 49 мм)
term_pitch = 44;          // квадрат 4 винтов (TME CC-215: 44 x 44)
term_insert_h = 12;       // футорка 12x6
term_boss_h = 5;          // внутренний бобышка под длинную футорку

driver_d = 147;
flange_d = 166;           // корзина Ø165 + 0.5 мм зазор на сторону
flange_depth = 4;
driver_bolt_circle = 156; // 4-Ø4.5 на окружности Ø156 через 45° (DL Audio Anaconda 165 Coax)
driver_screw_d = 4.5;
perimeter_hole = 15;      // отверстия баффла/передней рамки

// ------------------------------------------------------------
// Секция 1: передняя. Спереди рамка под баффл, сзади стык.
// ------------------------------------------------------------
module section1() {
    difference() {
        union() {
            difference() {
                cube([outer, outer, sec_d]);
                // внутренняя полость, открытая сверху (стык)
                translate([wall, wall, wall])
                    cube([inner, inner, sec_d - wall + over]);
                // окно под динамик в передней рамке
                translate([front_frame, front_frame, -over])
                    cube([front_open, front_open, front_frame + 2*over]);
            }
            // полка на стыке: снаружи 186, окно 146, глубина 15
            translate([wall, wall, sec_d - flange_t])
                difference() {
                    cube([inner, inner, flange_t]);
                    translate([flange_w, flange_w, -over])
                        cube([inner - 2*flange_w, inner - 2*flange_w,
                              flange_t + 2*over]);
                }
        }
        // 8 отверстий под футорки баффла (в передней рамке):
        // 3 сверху + 3 снизу + 2 по бокам
        for (x = [perimeter_hole, outer/2, outer - perimeter_hole])
            for (y = [perimeter_hole, outer - perimeter_hole])
                translate([x, y, -over])
                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);
        for (y = [outer/2])
            for (x = [perimeter_hole, outer - perimeter_hole])
                translate([x, y, -over])
                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);
        // 4 сквозных отверстия M4 в полке стыка + углубление под головку.
        // Болт вставляется из секции 1 (доступ через переднее окно) в
        // футорки секции 2; головка утоплена в полку.
        for (x = [front_frame + 5, outer - front_frame - 5])
            for (y = [front_frame + 5, outer - front_frame - 5]) {
                translate([x, y, sec_d - flange_t - over])
                    cylinder(h = flange_t + 2*over, d = bolt_d, $fn = 32);
                translate([x, y, sec_d - flange_t])
                    cylinder(h = head_h + over, d = head_d, $fn = 32);
            }
    }
}

// ------------------------------------------------------------
// Секция 2: задняя. Задняя стенка с портом и терминалом.
// В сборке поворачивается на 180° вокруг Y (z -> 300 - z) и ставится
// за секцией 1: стык на z=150, задняя стенка на z=288..300.
// ------------------------------------------------------------
module section2() {
    difference() {
        union() {
            difference() {
                cube([outer, outer, sec_d]);
                // полость, открытая сверху (стык); сзади остаётся стенка 12
                translate([wall, wall, wall])
                    cube([inner, inner, sec_d - wall + over]);
            }
            // полка на стыке
            translate([wall, wall, sec_d - flange_t])
                difference() {
                    cube([inner, inner, flange_t]);
                    translate([flange_w, flange_w, -over])
                        cube([inner - 2*flange_w, inner - 2*flange_w,
                              flange_t + 2*over]);
                }
        }
        // посадочное гнездо под съёмный фланец порта
        translate([port_cx, port_cy, -over])
            cylinder(h = port_seat_depth + over, d = port_seat_d, $fn = 64);
        // отверстие порта в задней стенке (левый нижний угол)
        translate([port_cx, port_cy, -over])
            cylinder(h = wall + 2*over, d = port_d + port_clearance, $fn = 64);
        // внутренний бобышка вокруг порта под футорки 12 мм
        translate([port_cx, port_cy, wall])
            difference() {
                cylinder(h = port_boss_h, d = port_flange_d, $fn = 64);
                translate([0, 0, -over])
                    cylinder(h = port_boss_h + 2*over,
                             d = port_d + port_clearance, $fn = 64);
            }
        // 4 футорки M4 крепления фланца порта
        for (dx = [-port_screw_pitch/2, port_screw_pitch/2])
            for (dy = [-port_screw_pitch/2, port_screw_pitch/2])
                translate([port_cx + dx, port_cy + dy, port_seat_depth])
                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);
        // круглое посадочное гнездо терминала 1-727G: Ø76 x 2.5
        translate([term_cx, term_cy, -over])
            cylinder(h = term_seat_depth + over, d = term_seat_d, $fn = 64);
        // внутренний бобышка под футорки 12 мм (стенка 12 + 5)
        translate([term_cx, term_cy, wall])
            difference() {
                cylinder(h = term_boss_h, d = term_seat_d, $fn = 64);
                translate([0, 0, -over])
                    cylinder(h = term_boss_h + 2*over, d = term_wire_d,
                             $fn = 64);
            }
        // отверстие под провода
        translate([term_cx, term_cy, -over])
            cylinder(h = wall + 2*over, d = term_wire_d, $fn = 64);
        // 4 футорки M4 по квадрату term_pitch (винты терминала)
        for (dx = [-term_pitch/2, term_pitch/2])
            for (dy = [-term_pitch/2, term_pitch/2])
                translate([term_cx + dx, term_cy + dy, term_seat_depth])
                    cylinder(h = term_insert_h + over, d = insert_d, $fn = 32);
        // 4 футорки M4 в полке стыка (открыты со стороны стыка)
        for (x = [front_frame + 5, outer - front_frame - 5])
            for (y = [front_frame + 5, outer - front_frame - 5])
                translate([x, y, sec_d - insert_h])
                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);
    }
}

// ------------------------------------------------------------
// Баффл 210 x 210 x 12, печать плашмя. Наружная сторона — сверху.
// ------------------------------------------------------------
module baffle() {
    difference() {
        cube([outer, outer, wall]);
        // сквозной вырез под динамик
        translate([outer/2, outer/2, -over])
            cylinder(h = wall + 2*over, d = driver_d, $fn = 128);
        // зенковка корзины снаружи (сверху)
        translate([outer/2, outer/2, wall - flange_depth])
            cylinder(h = flange_depth + over, d = flange_d, $fn = 128);
        // 4 винта динамика: 4-Ø4.5 на окружности Ø156 через 45°.
        // Отверстия внутри посадочной цековки Ø166; головки остаются на
        // фланце динамика, поэтому углубления в баффле не нужны.
        for (a = [45, 135, 225, 315])
            translate([outer/2, outer/2, 0])
                rotate([0, 0, a])
                    translate([driver_bolt_circle/2, 0, -over])
                        cylinder(h = wall + 2*over, d = driver_screw_d, $fn = 32);
        // 8 отверстий крепления баффла к секции 1: сквозные + головка
        for (x = [perimeter_hole, outer/2, outer - perimeter_hole])
            for (y = [perimeter_hole, outer - perimeter_hole]) {
                translate([x, y, -over])
                    cylinder(h = wall + 2*over, d = bolt_d, $fn = 32);
                translate([x, y, wall - head_h])
                    cylinder(h = head_h + over, d = head_d, $fn = 32);
            }
        for (y = [outer/2])
            for (x = [perimeter_hole, outer - perimeter_hole]) {
                translate([x, y, -over])
                    cylinder(h = wall + 2*over, d = bolt_d, $fn = 32);
                translate([x, y, wall - head_h])
                    cylinder(h = head_h + over, d = head_d, $fn = 32);
            }
    }
}

// ------------------------------------------------------------
// Съёмный порт фазоинвертора: Ø37, фланец Ø60 x 4, 4 винта M4.
// ------------------------------------------------------------
port_len = 120;
module port_tube() {
    difference() {
        union() {
            cylinder(h = port_len, d = port_d, $fn = 64);
            cylinder(h = port_flange_t, d = port_flange_d, $fn = 64);
        }
        translate([0, 0, -over])
            cylinder(h = port_len + 2*over, d = port_d - 2*port_wall, $fn = 64);
        // 4 отверстия M4 + углубления под головки во фланце
        for (dx = [-port_screw_pitch/2, port_screw_pitch/2])
            for (dy = [-port_screw_pitch/2, port_screw_pitch/2]) {
                translate([dx, dy, -over])
                    cylinder(h = port_flange_t + 2*over, d = bolt_d, $fn = 32);
                translate([dx, dy, -over])
                    cylinder(h = port_head_h + over, d = port_head_d, $fn = 32);
            }
    }
}

// ------------------------------------------------------------
// Печатная раскладка: детали в ряд, без пересечений.
// Для печати каждая деталь экспортируется отдельно.
// ------------------------------------------------------------
port_gap = port_flange_d + 5;       // фланец Ø60 + 5 мм зазор
port_row_x = 3*(outer + 30) + 5;    // 5 мм после баффла
section1();
translate([outer + 30, 0, 0]) section2();
translate([2*(outer + 30), 0, 0]) baffle();
port_len = 110;
translate([port_row_x, 0, 0]) port_tube();
port_len = 120;
translate([port_row_x + port_gap, 0, 0]) port_tube();
port_len = 135;
translate([port_row_x + 2*port_gap, 0, 0]) port_tube();
