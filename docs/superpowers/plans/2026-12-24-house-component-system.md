# House Component System Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Tracking issue:** [#446](https://github.com/Artem535/SketchCAD/issues/446)

**Goal:** Сделать компонент полноценной единицей дома и SketchCAD: `.sketchcad`-модель с параметрами из файла, вложенными компонентами и override, якорями, материалами, версионируемой библиотекой и общим OCCT-билдером; дом, AI и UI собирать из компонентов без C++-спецкода под каждый тип крыши/фасада.

**Architecture:** Параметры компонента берутся из `parameter_specs` его `.sketchcad`-модели; манифест добавляет якоря, материалы, роль, версию и зависимости. Композиция опирается на существующую `PartAssembly`/`AssemblyModel`-инфраструктуру: модель-родитель ссылается на дочерние компоненты с override параметров и transform/якорями. Общий загрузчик строит граф компонентов и рекурсивно собирает геометрию через существующие Part/script/OCCT-билдеры; `house-decl`, `HouseProject`, AI и UI работают с деревом экземпляров, а не с захардкоженными типами объектов. C++ остаётся только в generic-слое.

**Tech Stack:** C++20, Qt 6/QML, OCCT, существующие `PartDefinition`/`PartAssembly`/`PartParameter`/`evaluate_parameters`, GoogleTest, Qt Test, Filament/Mitsuba для визуальной проверки, Antora AsciiDoc.

## Global Constraints

- `include/sketchcad/` и `src/` (кроме существующего modeling-слоя) остаются без Qt и OCCT; параметры и граф компонентов — данные, геометрия — в modeling/house-слое.
- Единицы — миллиметры; все размеры конечные; ошибка не публикует частичную геометрию.
- `parameter_specs` из `.sketchcad` — источник истины для входных параметров компонента. Дублировать их в C++-каталоге запрещено.
- Никаких новых C++-билдеров под конкретный тип крыши/фасада: новый компонент добавляется файлом и манифестом.
- Пространство имён параметров явное: параметры компонента локальны; parent задаёт override; project scope доступен явно; одинаковые `width` у разных компонентов не конфликтуют.
- Сохраняется обратная совместимость существующих `house-decl`-деклараций на переходный период; старые команды компилируются через adapter-слой.
- Каждый инкремент: Antora-спека → GitHub issue с labels (`enhancement`/`bug`, `area:*`, `status:ready`) → RED-тест → реализация → полный CTest + license + Antora → PR с `Closes #N`.
- Android не проверялся; desktop-тесты не считать доказательством Android.
- Итог не является mesh/freeform-редактором; фотореконструкция остаётся ограниченной измерениями и качеством исходных данных.

## 0. Текущее состояние и границы

- `HouseObjectType.source` уже указывает на `.sketchcad`-модель; `parameter_specs` читаются из файла; `build_house_object_shape` умеет пересобирать `PartDefinition` с overrides.
- Но реестр компонентов, большая часть интерфейса и размещение зашиты в C++ (`house_object_library`, `house_declarative`, `HouseController`). Параметры дублируются в `HouseObjectType`.
- `HousePlanObject` — плоский список объектов; вложенных компонентов, общих якорей, дерева экземпляров и сохранения overrides нет.
- `PartAssembly` уже умеет внешние `.sketchcad`-модели, transform, constraints и assembly-решатель. Его нужно расширить параметрами/override и переиспользовать, а не строить второй assembly-механизм.
- `house-decl` теряет `param`-объявления при компиляции: в проекте остаётся только вычисленная геометрия.
- Аудит и semantic anchors know объекты по `type_id`/подписям; библиотечный компонент должен нести свои якоря и ограничения.
- UI показывает каталог из C++-реестра; AI reference/prompt захардкожены.

## 1. Целевая модель

### 1.1. Определение компонента

Компонент = каталог в библиотеке:

```text
house-components/<category>/<id>/
  component.json       # id, version, title, category, anchors, slots, deps
  model.sketchcad      # PartDefinition/сборка; parameter_specs — публичный интерфейс
  preview.png          # необязательное превью
```

Минимальный манифест:

```json
{
  "id": "roof.gable",
  "version": "1.0.0",
  "title": "Двускатная крыша",
  "category": "roof",
  "source": "model.sketchcad",
  "anchors": [
    {"id": "support", "origin": [0, 0, 0], "x": [1, 0, 0], "y": [0, 1, 0], "z": [0, 0, 1]},
    {"id": "ridge", "origin": [0, 0, 0], "x": [1, 0, 0], "y": [0, 0, 1], "z": [0, -1, 0]}
  ],
  "material_slots": ["roof", "fascia", "soffit"],
  "uses": [{"id": "fascia", "component": "trim.fascia", "version": ">=1.0.0"}]
}
```

- `parameter_specs` модели дают имя, тип, default, min/max, role (`input`/`derived`) и единицу. Это интерфейс компонента; C++ его не дублирует.
- Якоря — именованные локальные фреймы (`origin` + правая ориентация осей). Позже к ним добавляются совместимые роли/типы (например, `support` крыши должен соединяться с `eave` стены).
- Материал-слоты определяют, какие материалы можно переопределить у экземпляра.
- `uses` — объявленные зависимости; фактическое дерево вложенности находится в `model.sketchcad` (через `PartAssembly`/`AssemblyModel`).
- `version` — semver/строковый идентификатор; экземпляр хранит версию, библиотека умеет выбрать совместимую.

### 1.2. Экземпляр и композиция

```cpp
struct HouseComponentInstance {
  std::string id;                 // стабильный id в дереве
  std::string component_id;
  std::string version;
  std::map<std::string, std::string> parameters;  // выражения/значения в scope родителя
  std::map<std::string, std::string> materials;   // slot -> material id
  std::map<std::string, AnchorLink> anchors;      // child anchor -> parent anchor
  std::vector<HouseComponentInstance> children;
};
```

QML-подобное поведение:

- У компонента есть свойства (параметры). Родитель задаёт override по имени.
- Вложенный компонент видит свои параметры; override-выражения вычисляются в scope родителя.
- Project scope доступен только явно (например `project.width`); неявного одного глобального словаря нет.
- Есть типы значений: length/number/integer/boolean/enum/string/material/component? (состав уточняется в M1; material-слоты можно оставить отдельным словарём).
- Циклы зависимостей и циклы bindings — ошибка загрузки/компиляции.
- Значения по умолчанию, derived-параметры и валидация диапазонов берутся из файла/модели.

### 1.3. Якоря и размещение

- Компонент объявляет локальные якоря; экземпляр связывает якорь с якорем родителя или с project-фреймом.
- `HouseLevel`/стена предоставляет якоря (например, `eave.front`, `wall.front.face`). Это заменяет C++-логику `gable front`/`support` и label-эвристики.
- Для обратной совместимости старые `house-decl`-команды компилируются в экземпляры с автоматической привязкой к project-якорям; это adapter, а не новый C++-билдер.
- Assembly constraints/`AssemblyReference` переиспользуются, где совпадают; для точки/оси/плоскости нужен только преобразователь в компонентные якоря.

### 1.4. Геометрия и общий билдер

- Модель компонента — обычный `.sketchcad`: `PartDefinition` c features или script body; геометрия строится существующим modeling-слоем через OCCT.
- `PartAssembly`/`AssemblyModel` расширяются override параметров и вложенным разрешением; билдер рекурсивно собирает дочерние компоненты, применяет transform и материалы.
- Новые формы крыши/фасада — новые `.sketchcad`-модели и манифесты, без C++-команд вида `roof gable`.
- Кэш: ключ `(component id, version, resolved parameters, material slots)`; инвалидация при изменении параметров/зависимости.
- Ошибки: путь компонента/instance id/имя параметра/причина, без частичной публикации.

### 1.5. Persistence

- `HouseProject` хранит дерево экземпляров, параметры/overrides, версии компонентов, project scope и material overrides. Сохранение/открытие восстанавливает редактируемую параметрическую модель.
- Для старых проектов без дерева — fallback на текущие `HouseLevel`/`HousePlanObject`; при сохранении они либо остаются legacy, либо конвертируются в экземпляры (решение и тест миграции в M4).
- Формат проекта поднимает версию; декодер поддерживает старые версии.

### 1.6. Библиотека, AI, UI, аудит

- Библиотека — файловая, версионируемая, с превью/документацией; C++-реестр `house_object_library` постепенно становится только adapter-ом/legacy.
- AI-каталог и reference генерируются из манифестов: id, category, описание, параметры, якоря, примеры. Модель выбирает компоненты и значения; retrieval/валидация — часть контракта.
- UI: браузер библиотеки, размещение по якорям, инспектор параметров/материалов/вложенных overrides, пересборка/превью. Существующий HousePane сохраняет работу.
- Аудит проверяет граф/якоря/параметры и геометрию; спец-проверки по подписям заменяются метаданными/якорями компонентов.

## 2. План по этапам

### Task 1 (M0): ADR, инвентаризация и tracking issue

**Files:**
- Create: `docs/modules/ROOT/pages/house-component-system.adoc`
- Modify: `docs/modules/ROOT/nav.adoc`
- Create: `docs/superpowers/plans/2026-12-24-house-component-system.md` (этот файл)
- Create: GitHub tracking issue, labels `enhancement`, `area:ui`, `area:platform`, `status:ready`

**Interfaces:**
- Consumes: текущие `HouseObjectType`, `PartAssembly`, `HouseProject`, `house-decl`.
- Produces: утверждённые решения по формату, scope, anchors, версии, backward compatibility, migration.

- [x] **Step 1: Зафиксировать ADR** с решениями: файл+манифест; параметры из `parameter_specs`; явный scope; reuse `PartAssembly`; версия; migration.
- [x] **Step 2: Составить таблицу соответствия** текущих команд/типов (`roof gable`, `gable`, `porch`, `window`, `door`, ...) и будущих компонентов.
- [x] **Step 3: Создать tracking issue** и привязать каждый milestone к отдельному issue при старте.
- [x] **Step 4: Зафиксировать non-goals** (mesh, freeform sculpt, Android) и метрики приёмки.

**Exit criteria:** ADR и план доступны; tracking issue создан; следующий этап не меняет прод-код до появления спеки.

### Task 2 (M1): Ядро модели компонента и загрузчик библиотеки

**Files:**
- Create: `include/sketchcad/house_component.h`
- Create: `src/house_component.cpp`
- Create: `tests/house_component_test.cpp`
- Modify: `CMakeLists.txt`
- Maybe modify: `include/sketchcad/project_io.h`, `src/project_io.cpp` (metadata/project version)

**Interfaces:**
- `HouseComponentDefinition`: id, version, title, category, source path, parameters (из `parameter_specs`), anchors, material_slots, uses, dependencies.
- `HouseComponentAnchor`: id + frame (origin, x/y/z axes).
- `HouseComponentLibrary::load(root)`: сканирование `house-components/**/component.json`, валидация, ошибки дублей/циклов/неизвестных зависимостей.
- `HouseComponentInstance` (базовый контракт) с надмножеством полей из §1.2.

- [x] **Step 1: RED-тесты** на загрузку валидного компонента, параметры из файла, дубликат id, отсутствующий source, неизвестный параметр, цикл `uses`.
- [x] **Step 2: Реализовать DTO/парсинг** манифеста; параметры брать из `parameter_specs` модели, а не из C++.
- [x] **Step 3: Загрузчик библиотеки** с ошибками и ленивой/кэшированной загрузкой.
- [x] **Step 4: Проверка**, что добавление компонента файлом не требует C++-регистрации.

**Exit criteria:** `HouseComponentTest` зелёный; библиотека читает тестовый каталог; C++-каталог параметров не используется для новых компонентов.

### Task 3 (M2): Scope, bindings, override, вложенность

**Files:**
- Modify: `include/sketchcad/parameters.h`, `src/parameters.cpp` (typed values/scope, если нужно)
- Modify: `include/sketchcad/house_component.h`, `src/house_component.cpp`
- Modify: `include/sketchcad/part_definition.h`, `src/project_io.cpp` (override у `AssemblyModel` или отдельный component instance)
- Create: `tests/house_component_eval_test.cpp`

**Interfaces:**
- `resolve_instance(instance, parent_scope, project_scope) -> ResolvedInstance | Error`.
- Типы length/number/integer/boolean/enum/string/material; derived-параметры; проверка min/max/типов.
- Override-выражение видит параметры родителя; project scope только явно; ошибка при неизвестном имени/цикле.

- [x] **Step 1: RED-тесты**: parent→child override; nested 2 уровня; derived; material override; unknown param; type error; цикл bindings.
- [x] **Step 2: Реализовать scope/evaluator** без Qt/OCCT.
- [x] **Step 3: Расширить `HouseComponentInstance`** полями параметров/override; перенос в `AssemblyModel` — в M3 при сборке геометрии.
- [x] **Step 4: Ошибки** с instance path и именем параметра.

**Exit criteria:** вложенные компоненты и override вычисляются детерминированно; одинаковые имена у разных компонентов не конфликтуют.

### Task 4 (M3): Общий OCCT-билдер компонентов

**Files:**
- Create: `app/house/house_component_builder.h`, `app/house/house_component_builder.cpp`
- Modify: `app/house/house_object_builder.cpp` (legacy + generic adapter)
- Modify: `src/modeling/*` и/или `include/sketchcad/part_definition.h` (только если нужны новые feature types для loft/sweep/shell/boolean)
- Create: `tests/house_component_builder_test.cpp`

**Interfaces:**
- `HouseComponentBuilder::build(resolved_instance, library)` возвращает дерево `HouseComponentGeometry`; `compose_house_component_shape` собирает shape.
- Рекурсивная сборка из `ResolvedHouseComponent` с явным transform; material overrides в узлах; cache key.
- Поддержка `.sketchcad` part/script моделей; новые OCCT-операции добавляются как generic features, не как `if (type == roof_gable)`.

- [x] **Step 1: RED-тесты**: простая компонентная модель; вложенная; override меняет размер; material slot; ошибка missing source; cache miss/hit.
- [x] **Step 2: Реализовать рекурсивный билдер** и кэш.
- [x] **Step 3: Проверить одну существующую крышу** через компонентный билдер без отдельной C++-команды (vertical slice).
- [x] **Step 4: Убедиться**, что старый `house_object_builder` остаётся рабочим; adapter — при интеграции M5.

**Exit criteria:** геометрия компонента строится без C++-логики, зависящей от его id/типа; nested transform и overrides корректны.

### Task 5 (M4): Дерево экземпляров в `HouseProject` и persistence

**Files:**
- Modify: `include/sketchcad/house_levels.h` / `house_plan.h` (хранение дерева)
- Modify: `include/sketchcad/project_io.h`, `src/project_io.cpp`, `src/house_project_io.cpp`
- Modify: `src/house_plan.cpp` (балансировка/валидация)
- Create/modify tests: `tests/house_component_project_test.cpp`, `tests/house_project_io_test.cpp`

**Interfaces:**
- `HouseProject` получает component instance graph (или ссылку на корневой компонент) и project scope.
- Round-trip encode/decode; версия формата; миграция старого проекта; ошибка missing component/version.
- Пересборка после изменения override; сохранение не теряет `param`-выражения/overrides.

- [x] **Step 1: RED-тесты** round-trip, migration, override persistence, invalid tree/scope.
- [x] **Step 2: Формат хранения** и версионирование; детерминированный JSON.
- [x] **Step 3: Связь с legacy** `HouseLevel`/`HousePlanObject`.
- [x] **Step 4: Проверка round-trip** дерева и project scope; пересборка геометрии — M5.

**Exit criteria:** параметрическая модель переживает save/open; старые проекты открываются; missing/version errors управляемы.

### Task 6 (M5): `house-decl`, AI и UI переходят на компоненты

> M5g (PR #484, issue #483): эталонный house-decl с компонентной кровлей и секция reference `component_house`; legacy-команды сохранены. Осталось: root anchors, полный переход, live eval.

> M5a (PR #460, issue #459): runtime-каталог `house-components`, AI-секция `components` и `HouseController.component_library`. M5b (PR #462, issue #461): `component`-синтаксис, корневой контейнер и рендер в `HouseController`. M5c (PR #464, issue #463): вложенные компоненты `in PARENT use SLOT` и составной `roof.gable_trimmed`. M5d (PR #470, issue #469): `bind` для parent/project scope и `material` override. M5e (PR #472, issue #471): material override в цвете и flatten. M5f (PR #476, issue #475): QML-браузер и добавление/удаление экземпляров. M5h (PR #490, issue #489): инспектор параметров/материалов. M5i (PR #502, issue #501): house-only режим, пустые levels, `house.shell`. Осталось: полный переход со старых команд, live eval, legacy-реестры. M5j (PR #504, issue #503): root anchors из house.shell, AI reference component_only, tool enum/prompt. M5k (PR #506, issue #505): `house.shell_open` с проёмами, AI reference component_only, Filament house-only smoke. M5l (PR #508, issue #507): QML component-only test и roundtrip HouseController. M5m (PR #528, issue #527): set_component_transform/anchor и QML-поля at/rot/anchor.

**Files:**
- Modify: `src/house_declarative.cpp` (parse/compile `use`/instances; old commands -> adapter)
- Modify: `app/house/house_ai_agent.cpp`, `app/house/house_ai_reference.cpp`, `app/house/house_ai_plan.cpp`
- Modify: `app/house/house_controller.cpp`, QML house pane/panel files, `app/house/house_object_library.*`
- Create: `tests/house_component_decl_test.cpp`, UI/Qt tests

**Interfaces:**
- Новый синтаксис/или промежуточный adapter для `use`/instance; привязка параметров/якорей; project scope.
- AI reference строится из библиотеки; старые команды сохраняют совместимость.
- UI: каталог компонентов, вставка, инспектор overrides, пересборка.

- [ ] **Step 1: RED-тесты** на дом, собранный из компонентов; старые декларации; AI-каталог; UI-инспектор.
- [ ] **Step 2: Обновить компилятор** и mapping old commands.
- [ ] **Step 3: Обновить prompt/reference** и UI.
- [ ] **Step 4: Проверить** рендер и аудит репрезентативного дома.

**Exit criteria:** новый дом можно описать через компоненты; старые примеры проходят; AI/UI видят библиотеку без ручного C++-каталога.

### Task 7 (M6): Библиотека крыш

> M6b2/M7b (PR #480, issue #479): 7 новых деталей (fascia, bargeboard, soffit, ridge_cap, dormer, shutter, awning), всего 53 компонента. Осталось: параметрические якоря и сложные формы.

> M6a (PR #458, issue #457): 13/14 базовых кровельных компонентов. M6b1 (PR #466, issue #465): статические якоря и `anchor` в house-decl, формат v63. Осталось M6b2: параметрические якоря и новые формы (cross-gable, dormer, fascia/soffit, водостоки).

**Files:**
- Create: `house-components/roofs/**/component.json` + `model.sketchcad`
- Modify: library loader/tests, `app/house/house_controller.cpp` (root path/resolution), docs
- Tests: `tests/house_component_library_test.cpp` + geometry/render checks
- Maybe extend `src/modeling` features for loft/sweep/shell/thickness/boolean

**Components (minimum):**
- gable (ridge x/y and arbitrary rotation), hip, shed/lean-to, cross-gable/L/T composition, dormers front/side, arbitrary roof plane/loft, fascia/bargeboard/soffit, ridge/valley, gutter/downspout.
- Каждый компонент: exposed parameters, anchors (`support`, `ridge`, etc.), material slots; геометрия через OCCT features/script.

- [ ] **Step 1: RED-тесты** для каждого компонента: загрузка, параметры/overrides, anchors, build, bbox/volume, render, audit.
- [ ] **Step 2: Реализовать семейство** без C++-билдеров; общие геометрические примитивы вынести в generic features.
- [ ] **Step 3: Добавить превью/документацию** и AI-каталог.
- [ ] **Step 4: Проверить** хотя бы один дом из библиотеки, собранный только из компонентов.

**Exit criteria:** новая форма крыши добавляется файлом; библиотека крыш проходит тесты; геометрия и рендер согласованы.

### Task 8 (M7): Библиотека фасада

> M6b5/M7c (PR #496, issue #495): `roof.cross_gable`, `roof.gable_xl`, `window.arch`, `window.bay`, `door.double`; всего 58 компонентов.
> M6c/M7d (PR #516, issue #515): `roof.l_gable`, `window.vitrine`, `trim.corner_board`; всего 63 компонента.
> M6d/M7e (PR #520, issue #519): `roof.plane`, `porch.balcony`; всего 65 компонентов.
> M6e (PR #522, issue #521): `roof.valley`; всего 66 компонентов.
> M6f (PR #532, issue #531): `roof.loft`; всего 67 компонентов.





> M6b4 (PR #492, issue #491): root anchors `ground`/`roof_support`/`roof_center`, верхнеуровневый `anchor`, формат v64. Generator/examples используют roof_support. Осталось: wall/eave/floor anchors, live eval, M9b.
> M6b6 (PR #512, issue #511): wall/eave root anchors (4+4), всего 11 статических якорей.
> M6b7 (PR #518, issue #517): floor root anchor; всего 12 статических якорей.



> M6b3 (PR #482, issue #481): параметрические якоря (`origin_expr`/`x_expr`...), `ridge` у gable_y/gable_x; M3 применяет resolved anchors. Осталось: M6b4/M7c сложные формы и wall/eave anchors.

> M5e (PR #472, issue #471): material overrides применяются к цвету; flatten дерева по мировым узлам.

> M7a (PR #468, issue #467): 32 фасадных/отделочных компонента из существующих моделей; всего 46. Осталось M7b/c: новые формы, якоря wall/eave/floor, составной фасадный дом, QML/parent-scope.

**Files:**
- Create: `house-components/facade/**`, `house-components/trim/**`, docs, tests
- Modify: catalog/AI/UI.

**Components (minimum):**
- bay/еркер, window types (включая арочные/витринные варианты при поддержке OCCT), door variants, shutters, awning, fascia/bargeboard, corner boards, columns/railings, porch/balcony, material slots.
- Якоря на wall face/eave/floor; override материалов.

- [ ] **Step 1: RED-тесты** на параметры, anchors, вложения, материалы, геометрию.
- [ ] **Step 2: Реализовать** и добавить в каталог.
- [ ] **Step 3: Проверить** фасадный дом/фото-кейс и аудит.
- [ ] **Step 4: Задокументировать** примеры и ограничения.

**Exit criteria:** фасадные элементы добавляются компонентами; вложенность/override работают; AI может выбрать их по описанию.

### Task 9 (M8): Фото → компоненты: измерения, выбор и оценка

> M8c (PR #488, issue #487): `HouseComponentEval` — offline метрика (components/roofs/legacy/dimensions/score) и сравнение baseline с legacy. Осталось live AI/judge eval.
> M8d (PR #514, issue #513): component-only measurement baseline (house.shell + roof + window/door components), eval dimensions из shell, component-only preview render.
> M8e (PR #524, issue #523): offline eval CLI `house_component_eval` + CTest baseline; windows/doors из компонентов учитываются.
> M8f (issue #535): component-only scene settings/material mapping/render-kind; live judge component score 22→24, structure 18→30; legacy 58/62. Live eval report — house-component-live-eval.adoc.
> M8g (issue #537): scene.tree/shrub/fence и component_carport reference; reference render 24/40, паритет не достигнут.
> M8h (issue #539): scene colors, grass_green, geometry-тест посадки carport reference; reference 35/48, паритет не достигнут.
> M8i (issue #541): doubleSided Filament material; live component AI 54/66, roof ok; legacy 58/62, паритет почти достигнут.
> M8j (issue #543): центрированные origin gable/door, glazing, запрет scene в reference/prompt; clean AI 55/70 (legacy 58/62), geometry/roof ok.
> M8k (issue #545): центрированы site/porch origins, убраны лишние front_path; ISO live AI 60/72 (legacy 58/62), geometry/material ok.
> M8k follow-up: paving убран из reference/prompt; live AI 58/70 (legacy 58/62), scene off.
> M8k follow-up 2: возвращён driveway строго под навесом; live AI 55/70 (legacy 58/62), лишних площадок нет.









> M8b (PR #486, issue #485): `house_declaration_from_measurements` и tool `build_house_from_measurements` — детерминированный компонентный baseline из measurement brief. Осталось live eval/сравнение score.

> M8a (PR #474, issue #473): structured measurement brief, `set_house_measurements`, fixtures photo-house-reference/brown-cottage. Live-фото eval и baseline ещё впереди.

**Files:**
- Modify: house AI plan/prompt/reference, `house_ai_judge`, `house_ai_review`
- Create: structured photo brief/measurement schema and tests; eval fixtures.
- Modify: `house_ai_live`, offline eval harness, docs.

**Interfaces:**
- AI получает каталог компонентов и структурированные измерения (ширина/глубина/этажность/крыша/фасад/материалы).
- Выбор компонентов + параметры/материалы; ограничения диапазонов; проверка anchors.
- Итеративный judge/reviewer; метрики качества на фиксированных фото.

- [ ] **Step 1: Зафиксировать eval-набор** (включая коричневый коттедж) и baseline.
- [ ] **Step 2: RED-тесты** на каталог, выбор компонентов, overrides, ошибки измерений.
- [ ] **Step 3: Реализовать** генерацию/валидацию и обновить prompt.
- [ ] **Step 4: Прогнать** eval, сравнить score/структуру/геометрию; зафиксировать улучшение.

**Exit criteria:** модель собирается из компонентов и измерений, а не из захардкоженных команд; eval показывает измеримый прирост; ограничения честно записаны.

### Task 10 (M9): Валидация, аудит, производительность, миграция и очистка

> M9d (PR #500, issue #499): Filament smoke-рендер `component_house` с сохранением `component-house.png`; non-black проверка.

> M9c (PR #498, issue #497): `house-component-status.adoc` — фактический статус M0–M9c, migration matrix и ограничения; handoff/README обновлены. Runtime-код не менялся.
> M9e (PR #510, issue #509): legacy→component mapping перенесён в `component.json` (`legacy_object_id`), C++ таблица удалена. Осталось: реестры метаданных/placement, live eval.
> M9f (PR #526, issue #525): тест `EveryMigratedObjectIsComponentBacked` по всем типам house_object_library; добавлены facade_* mappings.
> M9g (PR #530, issue #529): M2 limits: depth 64, instances 4096; тесты reject/allow.
> M9h (PR #534, issue #533): итоговый acceptance report M0–M9 с доказательствами и ограничениями.





> M9b (PR #494, issue #493): legacy roof/facade objects строятся через `house-components` + M2/M3, с `component_backed` и fallback. Осталось M9c: удалить legacy-реестры/placement и обновить examples/handoff.

> M9a (PR #478, issue #477): `audit_house_components` — counts/anchors/bbox/errors, детерминизм и 100 повторных экземпляров. Осталось M9b: миграция реестров/примеров, документация/handoff, визуальные регрессии.

**Files:**
- Modify: audit modules, `house_controller`, `house_object_library`, examples, docs, `house_project_io`, CMake/tests.
- Create: performance benchmark/tests.

**Work:**
- Валидация манифестов/якорей/параметров/циклов; аудит графа компонентов и геометрии; проверка anchors и wall/roof invariants.
- Кэш, лимиты глубины/числа компонентов, детерминизм, ошибки.
- Удалить захардкоженные реестры/параметры/размещение для мигрированных компонентов; legacy adapter оставить только для совместимости.
- Обновить примеры, Antora, AI reference, README/handoff.
- Полный CTest, license, Antora, визуальные регрессии.

**Exit criteria:** нет C++-спецкода для мигрированных крыш/фасадов; библиотека расширяется файлом; тесты/доки/производительность в норме; старые декларации по-прежнему работают.

## 3. Приёмка всей программы

1. Новый компонент (крыша/фасад/trim) добавляется каталогом `.sketchcad`+манифест и становится доступен `house-decl`, AI и UI без изменения C++.
2. Параметры компонента читаются из `parameter_specs`; override, вложенность, project scope, material slots и ошибки покрыты тестами.
3. Компонентные экземпляры хранятся в `HouseProject`, переживают save/open и пересобираются после изменения параметров.
4. Якоря/размещение generic; аудит не зависит от подписей объектов для мигрированных компонентов.
5. Библиотека крыш и фасадов покрывает согласованный список M6/M7; есть превью, документация, AI-каталог.
6. Дом из фото собирается через измерения+компоненты; eval и визуальные проверки зафиксированы; ограничения честно описаны.
7. Полный CTest, license, Antora; обратная совместимость `house-decl`; Android не заявляется.

## 4. Риски и меры

- **Сложность формата:** сначала ADR и миграция; не менять `.sketchcad` необратимо; версия формата и декодер старых проектов.
- **OCCT-производительность/надёжность:** кэш, лимиты, проверка валидности solids; generic features вместо копипасты.
- **AI-контекст/выбор:** каталог по категориям/retrieval, обязательные параметры, валидация; не давать весь мир одним промптом.
- **Ошибки вложенных overrides:** явные scope/пути instance, RED-тесты на циклы/типы.
- **Фототочность:** компоненты не заменяют измерения; M8 обязателен; не обещать фотограмметрию.
- **Обратная совместимость:** adapter для старых house-decl; не удалять legacy до миграции примеров/тестов.

## 5. Очерёдность

M0 → M1 → M2 → M3 → M4 → M5; M6/M7 могут идти после M3/M4 и параллельно; M8 после M6/M7; M9 завершает. Каждый milestone начинается отдельной спекой/issue и заканчивается PR; они не смешиваются в один PR.

## 6. Проверка окружения

- Core: `cmake -S . -B build/core -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_INSTALLED_DIR=... -DVCPKG_MANIFEST_INSTALL=OFF -DSKETCHCAD_BUILD_APP=OFF`.
- Full desktop: Clang + `SKETCHCAD_BUILD_MODELING=ON` + `SKETCHCAD_BUILD_3D_SPIKE=ON` + `SKETCHCAD_BUILD_FILAMENT=ON` + Mitsuba for render tests.
- `ctest --test-dir build/<config> --output-on-failure`, `npm run check:license`, Antora (clone to build/antora-checkout so `.git` is a real directory; symlink main `node_modules`).
- Визуальная проверка — через `house_ai_live --render-only` и проект в приложении, с учётом `LIBGL_ALWAYS_SOFTWARE=1`/`xvfb-run` в headless.
