// Each entry names the wire value read and written for one DOM kind.
// A pair supplies separate labels where parsing normalizes the input.
(() => {
  const formats = {
    JSON: {
      Null: 'Null', Bool: 'Boolean', Int64: 'Integer', Uint64: 'Integer',
      Double: 'Number', String: 'String', Array: 'Array', Object: 'Object',
    },
    TOML: {
      Bool: 'Boolean', Int64: 'Integer', Double: 'Float', String: 'String',
      Array: 'Array', Object: 'Table', LocalDate: 'Local date', LocalTime: 'Local time',
      LocalDateTime: 'Local date-time', OffsetDateTime: 'Offset date-time',
    },
    YAML: {
      Null: 'Null', Bool: 'Boolean', Int64: 'Integer', Uint64: 'Integer',
      Double: 'Float', String: 'String', Array: 'Sequence', Object: 'Mapping',
    },
    MessagePack: {
      Null: 'Nil', Bool: 'Boolean', Int64: ['Integer / unsigned integer', 'Integer'],
      Uint64: 'Uint64', Double: ['Float32 / Float64', 'Float64'],
      String: 'String', Binary: 'Binary', Array: 'Array', Object: 'Map',
      Instant: 'Timestamp extension', Extension: 'Other extension',
    },
    CBOR: {
      Null: 'Null', Bool: 'Boolean', Int64: 'Integer', Uint64: 'Unsigned integer',
      Double: ['Float16 / Float32 / Float64', 'Float64'], String: 'Text string',
      Binary: 'Byte string', Array: ['Array / typed array', 'Array'], Object: 'Map',
    },
    BSON: {
      Null: 'Null', Bool: 'Boolean', Int64: ['Int32 / Int64', 'Int64'],
      Double: 'Double', String: 'String', Binary: 'Binary', Array: 'Array',
      Object: 'Embedded document', Instant: 'UTC datetime', Decimal128: 'Decimal128',
      ObjectId: 'ObjectId', BsonTimestamp: 'Logical timestamp',
    },
    FlexBuffers: {
      Null: 'Null', Bool: 'Boolean', Int64: ['Integer / unsigned integer', 'Integer'],
      Uint64: 'Unsigned integer', Double: 'Float', String: 'String',
      Binary: 'Blob', Array: 'Vector', Object: 'Map',
    },
  };

  function convert(from, to, kind) {
    const value = formats[to][kind];
    const result = Array.isArray(value) ? value[1] : value;
    if (kind === 'Instant' && to === 'TOML')
      return ['UTC offset date-time', 'Reads back as OffsetDateTime.'];
    if (kind === 'Uint64' && !result)
      return [null, 'Exceeds the signed 64-bit range.'];
    if (kind === 'Instant' && to === 'BSON')
      return [result, 'Must fit exactly in signed 64-bit milliseconds.'];
    if (kind === 'Binary' && from === 'BSON' && to !== 'BSON' && result)
      return [result, 'Only BSON subtype 0 is accepted.'];
    if (kind === 'Double' && to === 'JSON' && from !== 'JSON')
      return [result, 'Only finite numbers are accepted.'];
    if (kind === 'Int64' && to === 'BSON')
      return [result, 'Even small integers use 64 bits.'];
    return [result];
  }

  function typeLabel(cell, name) {
    const code = document.createElement('code');
    code.textContent = name;
    cell.append(code);
  }

  function heading(cell, format, suffix = '') {
    cell.textContent = format + suffix;
    const ns = format === 'MessagePack' ? 'msgpack' : format.toLowerCase();
    addNote(cell, 'hosq::' + ns);
  }

  // A schema choice for the same input, independent of DOM serialization.
  const genericTypes = {
    Double: 'Float64', Binary: 'Bytes', Array: 'Array<E>', Object: 'Mapping<K, V>',
  };

  function inputRow(body, from, kind, wire) {
    const row = body.insertRow();
    const label = document.createElement('th');
    label.scope = 'row';
    typeLabel(label, Array.isArray(wire) ? wire[0] : wire);
    if (kind === 'Int64' && formats[from].Uint64)
      addNote(label, 'INT64_MIN to INT64_MAX');
    if (kind === 'Uint64')
      addNote(label, 'Above INT64_MAX through UINT64_MAX');
    row.append(label);
    typeLabel(row.insertCell(), 't::' + (genericTypes[kind] ?? kind));
    typeLabel(row.insertCell(), kind);
    return row;
  }

  function writeCell(row, from, to, kind) {
    const cell = row.insertCell();
    const [output, note] = convert(from, to, kind);
    if (output) typeLabel(cell, output);
    else {
      cell.textContent = 'Unsupported';
      cell.className = 'unsupported';
    }
    if (note) addNote(cell, note);
  }

  const panel = document.getElementById('format-pair');
  const [source, target] = panel.querySelectorAll('select');
  for (const format of Object.keys(formats)) {
    source.add(new Option(format, format));
    target.add(new Option(format, format));
  }
  target.value = 'BSON';

  function addNote(cell, text) {
    const detail = document.createElement('small');
    detail.textContent = text;
    cell.append(detail);
  }

  function render() {
    const from = source.value;
    const to = target.value;
    const heads = panel.querySelectorAll('thead th');
    heading(heads[0], from, ' input');
    heading(heads[3], to, ' output');
    const body = panel.querySelector('tbody');
    body.replaceChildren();
    for (const [kind, wire] of Object.entries(formats[from])) {
      const row = inputRow(body, from, kind, wire);
      writeCell(row, from, to, kind);
    }
    panel.querySelector('.pair-summary').textContent = from + ' → DOM → ' + to;
    const notes = [];
    if ([from, to].includes('BSON')) notes.push('BSON requires a root document and keys without NUL.');
    if ([from, to].includes('TOML')) notes.push('TOML requires a root table and unique keys.');
    if (['CBOR', 'MessagePack'].includes(from) && !['CBOR', 'MessagePack'].includes(to))
      notes.push('The destination requires string keys.');
    if (from === 'CBOR') notes.push('Typed arrays become ordinary arrays. Other tags are unwrapped.');
    if (!notes.length) notes.push('Containers follow the same rules for each nested value.');
    panel.querySelector('.pair-notes').textContent = notes.join(' ');
  }

  panel.addEventListener('change', render);
  panel.querySelector('button').addEventListener('click', () => {
    [source.value, target.value] = [target.value, source.value];
    render();
  });
  render();
  panel.hidden = false;
})();
