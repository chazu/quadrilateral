---
status: accepted
---

# A library law names the kernel operation that computes it, and a kernel reports rates to the stepper of the host

## The problem

The lines between authored content and the internals of the system are not clear. Four facts of the code show it:

- **A kernel has the form of one component.** `native.conduction` has the slots `hot.temperature` and `cold.temperature`. The world makes one copy of it for each wall, and each copy has its own rule for the length of a step.
- **The front end knows kernels by name.** `qi_find_kernel` in `src/front/elab.c` has the list `{ qk_conduction() }`, and it compares names such as `"native.diffusion"`.
- **The wall states its physics twice.** `examples/thermal.quad` has the law `flow`, with the comment "for the reader: the kernel does not need it". `src/kernels/conduction.c` has the same physics in C. Nothing compares the two.
- **Three places decide the length of a step:** `native.conduction`, `native.rate`, and the group stepper of ADR 0027.

The work list (`docs/step-method-open-problems.md`, problem C) shows the cost. A wall in C is outside the group stepper. It limits 99 % of the steps of the pipe input and 63 % of the steps of the plant.

## What the sources say

The design document (`quadrilateral-design.md`):

- "Quadrilateral owns the semantics of a phenomenon. External code can implement the algorithm that evaluates it." (section 12.1)
- "A native kernel is an implementation of a declared relation." (section 12.1)
- "A large heat-transfer problem can compile into an optimized numerical kernel." (section 5)
- "Each phenomenon can have several interchangeable evaluators." (section 12.3)
- The sketch of the wall in section 9.3 has the line `evaluator: "native.conduction"`. So content that names an evaluator is a part of the design.

The first conversation (`Brigadoon Triangle Language (2026-11-20).md`, line 1020): "the language could distinguish the mathematical relation from the directions in which an implementation can efficiently evaluate it."

ADR 0009 section 9 reserves the flag `QK_RATES` for a kernel that "reports the rates of change of its slots and does not advance itself". The host "groups tightly coupled rate kernels and solves each group as one system". ADR 0027 built the host side of that for the flows of `native.rate`.

## The decisions of the project owner

The project owner decided these six points in the discussion that ended on 2026-11-28:

1. A kernel is for a domain of physics: heat transfer, thermodynamics, fluid dynamics, astrodynamics, mechanical dynamics. No kernel is for one component, such as a wall. There is a standard set of kernels, and a kernel has operations.
2. A library owns each common law. Content refers to the law and does not state it inline.
3. The library type has the law and one line that names a kernel operation.
4. An author can write a law. The compiler turns it into propagators, and no kernel handles it.
5. In one problem, a kernel handles each part that it can handle. Only the part with the laws of the author costs more.
6. A kernel reports rates and does not step. One stepper in the host steps all flows together.

The owner decided six more points on 2026-11-29:

7. The mark is the field `evaluator`.
8. A run with the kernels and a run with the laws only agree inside the tolerance, and not bit for bit.
9. A kernel of the standard set computes with ranges and with whole numbers. A kernel with single values in floating point can come later, for kernels from outside.
10. If an operation cannot do what the content needs, the system uses the laws for that thing. `quad ir` shows which things run on a kernel, which do not, and why.
11. The system sets the digits of a computed field. ADR 0030 has this point.
12. The library names a type by its law, such as `#Conduction`. A component such as `#Wall` is content.

The owner decided one more point on 2026-11-29, with ADR 0031:

13. A kernel exports its types, and content refers to them. An author does not copy a law to use a kernel. The words of the owner: "Kernels should export entities which can be referenced in content to avoid this duplication." The owner agreed to this form: a kernel carries its types, and a load of the kernel `heat` gives content those types under the package name `heat`.

Each other point of this ADR is a detail that the owner did not decide. The section "What this ADR adds to the short form" lists them.

The owner accepted this ADR on 2026-11-29, after the build. The section "Notes from the implementation" says what the code has and what it does not have.

## Decision

### 1. Three tiers

| Tier | What it is | What it knows |
|---|---|---|
| The system | The language, the IR, the network, the scheduler, the stepper | No physics, and no name of a kernel |
| The kernels | One kernel for each domain of physics: its operations in C, and the types that it exports in Quadrilateral | The laws of its domain, and their fast arithmetic |
| The content | The files of an author, in Quadrilateral | The things of one simulated world, and each law that no kernel exports |

The **library** of a kernel is the set of the types that the kernel exports. A **library type** is one of them. The library is a part of the kernel, and it is not a part of the content.

### 2. The law and its mark

A library type has the complete law and one line that names a kernel operation. The type has the name of its law:

```
#Conduction: #Phenomenon & {
    hot:  #ThermalPort
    cold: #ThermalPort
    conductance: %conductance
    power: %energy / %time
    flow:  .power == .conductance * (.hot.temperature - .cold.temperature)
    heat:  #Interaction & { source: .hot.energy, sink: .cold.energy, rate: .power }
    evaluator: "heat.conduction"
}
```

The kernel `heat` exports this type, and content refers to it with the package name of the kernel: `heat.#Conduction`. A component is content, in one line: `#Wall: heat.#Conduction`. A door, a window and the wall of a pipe use the same library type. No author copies the law.

- The law is the meaning. The type is complete with no mark, and it then runs as the content of an author runs.
- The mark is the last line. It is only for speed. `heat` is the kernel, and `conduction` is its operation.
- Today the compiler refuses a rate and an evaluator in one phenomenon ("with rates or with a kernel, and not with both"). For an operation that reports rates, both are necessary.

### 3. A kernel operation

- An operation has slots, as a kernel has today (ADR 0009 section 2). `heat.conduction` reads two temperatures and a conductance, and it writes the rate.
- An operation names the laws of the type that it computes (here `flow`). The compiler checks that the type has them. The host does not run the propagators of those laws while the kernel is in use.
- The system collects each marked thing of the world. The kernel gets all rows of an operation in one call: one row for each marked thing.
- A kernel does not belong to one phenomenon. Today the world gives a phenomenon at most two kernels of its own.
- **An operation that does not fit.** A law has no direction, and an operation computes one direction. If the content needs another direction (for example a conductance from a known power), the system uses the propagators of the law for that thing. This is no error. `quad ir` shows for each marked thing if a kernel runs it, and if not, why.

### 4. The kernel reports rates

- An operation of this kind has no `predict` and no `advance`. This is the kind `QK_RATES` of ADR 0009 section 9.
- At each read of the laws, the host calls the kernel. The kernel writes its rate cells.
- The stepper of ADR 0027 reads a rate cell of a kernel as it reads a rate cell of a law. A flow of a marked thing is a flow of the group.
- So one place decides the length of a step of a group: the stepper. An operation has no step rule.
- The stepper also reads the laws over the path of a step (ADR 0027 section 3a). There each stock has a range. So an operation computes with ranges: its result contains each value that the law gives for the inputs in their ranges.
- A kernel with single values in floating point is not in this ADR. For such a kernel the host would run the laws for the path check.

### 5. The law of an author

A type with no mark gets propagators, and its flows are in the group. Nothing changes for it. In a world with 1000 library walls and one wall of an author, the host runs the propagators of that one wall only.

### 6. The result with the mark and with no mark

- A run with the kernels and a run with the laws only agree inside the tolerance of each flow. They are not the same bit for bit: two correct ranges of one rate can differ in their last digits.
- Each of the two runs is the same on each platform, bit for bit, as today. A kernel of the standard set has the flag `QK_PORTABLE`.
- **The check.** A test build runs each covered law next to its kernel operation, and compares the two ranges at each read. Ranges with no common value are a defect of the kernel. The tool has an option that turns all marks off.

### 7. A kernel with a method of its own

The kind Evolution of ADR 0009 stays, for a domain whose kernel does more than a law, such as an orbit with an exact formula. Such a kernel advances itself, and its coupling to a group is explicit. This is the exception.

### 8. Where the parts are

- The front end has no name of a kernel. The program that uses the library gives it the list of the kernels. `QiOptions.kernels` is that list today, and `qi_find_kernel` reads it before its own list.
- The standard set of kernels is a library of its own, and not a part of `libquad.a`.
- A kernel carries its library. A program that gives the front end a kernel gives it the types of that kernel with it. An author names no library file.
- The types of a kernel have the package name of the kernel: `heat.#Conduction`, `heat.#HeatStore`.
- The first version of this ADR said: "The standard library of types is a directory of `.quad` files." Decision 13 of the owner replaces that line.

### 9. What this replaces

- `native.conduction` becomes the operation `heat.conduction` of a heat kernel. Problem C of the work list ends with it.
- `native.rate` goes when the group step is the default (ADR 0027 section 9). This ADR needs the group step.
- The room kernels (`native.diffusion`, `native.room.refine`, `native.room.abstract`) do not change in this ADR.

## What this ADR adds to the short form

The owner did not decide these points:

1. The mark has the form `kernel.operation`.
2. An operation names the laws that it computes, and the host does not run their propagators (section 3).
3. The kernel gets all rows of an operation in one call (section 3). The discussion said "the whole problem", and the owner did not object.
4. The check build, and the option that turns all marks off (section 6).
5. The kind Evolution stays as the exception (section 7).
6. The kernels are a library of their own, and the front end gets them as a list (section 8).
7. The room kernels do not change (section 9).
8. For decision 13: how a kernel in C carries its types, and the rule for the kinds of a library (open point 8).

On 2026-11-29 the owner left four points to the build:

- The gains of a covered law.
- An operation for the law that gives a room its temperature.
- The layout of the kernel library.
- Marked types inside models.

## Acceptance tests

1. The two rooms with library types run with the marks and with no marks. The end values agree inside the tolerance.
2. The pipe, the heater and the plant run with marked walls. The step counts are near the counts of "wall as content" in the work list (4181, 1931, 14989). The plant is not slower than its 1.49 s.
3. A world has many library walls and one wall of an author. The count of the propagator runs for each step does not grow with the count of the library walls.
4. A test kernel has a wrong factor. The check build reports it at the first read.
5. No file of the system or of the front end has the name of a kernel.
6. A marked wall has a known power and no conductance. The laws compute the conductance, and `quad ir` says that no kernel runs this wall, with the reason.
7. Each test passes, also with the sanitizers, and `tests/regress/run.sh` passes.

## Open points

1. **The test for the direction.** Section 3 says what the system does when an operation does not fit. How the compiler sees that case is not written.
2. **Gains.** The stepper uses the gain of a flow as a hint (ADR 0027 section 4). The compiler makes gain cells from the law. For a covered law, the kernel can report the gain, or the stepper can work with no gain. A measurement in the build decides.
3. **Derived values.** A wall reads the temperature of a room, and the law `storage` of the room computes it. If that law has no mark, its propagators run at each read. A second operation (`heat.storage`) is the probable answer. The build decides.
4. **One thing with no kernel.** An author can copy a library type with no mark, and the tool has the option for all marks. A shorter form for one instance waits until someone needs it.
5. **Models.** A marked type inside a model that switches. The group step supports models only in part (problem F of the work list).
6. **Names.** The names of the standard kernels, of their operations, and of the directories.
7. **Two kernels for one law.** The design allows several evaluators for a phenomenon, and the runtime selects one. With the mark in the library, a second kernel needs a second mark or a list of the kernel. Later.

8. **The form of an export** (decision 13). Three details are open:
   - How a kernel in C carries its types: as text in the kernel, or as a file that the kernel names.
   - The kinds. A library also has kinds, such as `%energy`. A copy of `library/heat.quad` with the line `package heat` does not load today. Its line `%temperature: { scale: -6 }` then makes a new kind `heat.%temperature`, and that kind needs a dimension.
   - If a type name with no package, such as `#Conduction`, stays valid for a time.

## Considered options

For the link between a law and a kernel:

- **The library marks the law (chosen).** Simple, and the design sketch has this form.
- **The kernel lists the library types that it handles.** Two kernels can then offer one law. It is one more list to keep correct. It can come later (open point 7).
- **The system matches the form of a law.** A law of an author could also get a kernel. It is hard to build, and a small change of a law loses the kernel with no message.

For the meeting of a kernel and the laws of an author:

- **The kernel reports rates (chosen).** One stepper, and the cost of a law of an author is the read of that law only.
- **Each side steps alone.** This is today's form. A law of an author with a tight coupling makes both sides take short steps. It stays for section 7.
- **The kernel steps inside an assumed range of its inputs.** The kernel predicts again each time an input leaves its range.

## Consequences

- A kernel in the standard set must compute with ranges and with whole numbers. This is more work for the author of a kernel than floating point.
- The physics of a library type is in two places, as today. The law is in the library of the kernel, and the arithmetic is in the operation in C. The check build now compares them. The two places belong to the kernel. The content of an author has neither.
- The world needs kernels that belong to the world and not to one phenomenon. This changes the first version of the scheduler (`include/quad/world.h`).
- The error for a rate together with an evaluator goes for an operation that reports rates. It stays for a kernel that advances itself.
- A kernel that reports rates is fast only if the host can skip the propagators that it covers. Open points 1 to 3 decide how much it can skip.

## Notes from the implementation

The work list (`docs/step-method-open-problems.md`, "ADR 0029: the heat kernel, 2026-11-29") has the results of the build and of each acceptance test. This section has only the differences from the text above.

- **The export of decision 13 is built** (2026-11-30). The next section has it.
- **The kernel and the laws agree bit for bit** in each input of the work list. Decision 8 asks only for agreement inside the tolerance.
- **Acceptance test 3 passes in part.** No law of the library runs. The propagator runs still grow with the count of the walls, because of the copies that the rate kernel needs.
- **Acceptance test 5 passes in part.** The system does not have the name `heat`. The older kernels (`native.conduction`, `native.rate`, the room kernels) are still in `libquad.a`.
- **The fit test is strict.** If a law of an author reads the temperature of a store, the storage law of that store runs as propagators. In `examples/satellite.quad` this is the case for each of the three stores.
- **`native.conduction` is still there**, and `examples/thermal.quad` still names it.

## Notes from the implementation of decision 13 (2026-11-30)

A kernel now exports its types. Content names no library file, and it refers to a type as `heat.#Conduction`.

- **The kernel carries its library as text.** `QkKernel` has the field `library`: Quadrilateral source with the line `package NAME`. The library of `heat` is `kernels/heat.quad`, next to `kernels/heat.c`. The build makes a C string from it. The directory `library/` is gone.
- **The compiler loads the library with the kernel.** `qi_compile` adds the library of each kernel of its options before the sources of the author. A diagnostic names it `heat.quad`. A library with no line `package NAME` for its kernel is an error.
- **A kernel also exports its kinds:** `heat.%energy`, `heat.%temperature`, `heat.%capacity` and `heat.%conductance`. Content uses them for a value that meets a type of the kernel. This is the answer to the second detail of open point 8. `heat.%temperature` has its own dimension line, because a kind in a package is a new kind.
- **The package of a kernel is closed.** The language has two rules for a package. A file of a package can add to a type that the root declares with the same name. A plain name finds a declaration in a package, if one package has it. Neither rule holds for the package of a kernel. So `#Conduction` with no package is not the type of the kernel, and content can have its own type with that name. `examples/thermal.quad` has its own `#ThermalPort`, and it loads next to the kernel. This is the answer to the third detail of open point 8: the short name is not valid.
- **With no kernel, content has no library.** The message is "heat.#HeatStore is not a type that #Room can inherit from".
- **No result changed.** The 71 regression cases have no difference. The examples and the tests refer to `heat.#HeatStore` and name no file.
- `test_heat_export` has the tests.

The owner did not decide these details: the text in the kernel, the kinds under the package name, and the closed package.

