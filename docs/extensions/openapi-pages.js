'use strict'
// haven-io: Antora extension that turns docs/openapi.yaml into the "API reference" page
// (api-reference.adoc) of every version of the component (en, fr), and attaches the
// file itself (attachment$openapi.yaml). Descriptions stay in English (they come from
// the file); headings and labels follow the language of the version.
const fs = require('node:fs')
const path = require('node:path')
const yaml = require('js-yaml')

const LABELS = {
  en: {
    title: 'API reference',
    description: 'Every endpoint of the board\'s HTTP API, generated from openapi.yaml.',
    intro: 'This page is generated from the {file} file (OpenAPI {version}), which you can also open in tools such as Postman or Insomnia.',
    note: 'How to call the API (protection, password, examples): see xref:api.adoc[].',
    summary: 'Summary',
    method: 'Method',
    route: 'Route',
    purpose: 'Purpose',
    header: 'Required header',
    body: 'Request body',
    example: 'Example',
    responses: 'Responses',
    content: 'Content',
    schemas: 'Data types',
    field: 'Field',
    type: 'Type',
    details: 'Description',
    required: 'required',
    arrayOf: 'array of',
    oneOf: 'one of',
    defaultValue: 'default',
    and: 'and',
    file: 'file',
    colon: ':'
  },
  fr: {
    title: 'Référence de l\'API',
    description: 'Toutes les routes de l\'API HTTP de la carte, générées depuis openapi.yaml.',
    intro: 'Cette page est générée depuis le fichier {file} (OpenAPI {version}), que vous pouvez aussi ouvrir dans des outils comme Postman ou Insomnia. Les descriptions viennent de ce fichier et restent en anglais.',
    note: 'Comment appeler l\'API (protection, mot de passe, exemples) : voir xref:api.adoc[].',
    summary: 'Résumé',
    method: 'Méthode',
    route: 'Route',
    purpose: 'Rôle',
    header: 'En-tête obligatoire',
    body: 'Corps de la requête',
    example: 'Exemple',
    responses: 'Réponses',
    content: 'Contenu',
    schemas: 'Types de données',
    field: 'Champ',
    type: 'Type',
    details: 'Description',
    required: 'obligatoire',
    arrayOf: 'tableau de',
    oneOf: 'une valeur parmi',
    defaultValue: 'par défaut',
    and: 'et',
    file: 'fichier',
    colon: ' :'
  }
}

const METHODS = ['get', 'post', 'put', 'patch', 'delete']

// Table cells: a "|" would start a new cell.
const cell = (text) => String(text == null ? '' : text).replace(/\|/g, '\\|').trim()
const literal = (text) => '`+' + String(text) + '+`'
const refName = (ref) => ref.split('/').pop()
const schemaLink = (name) => `<<schema-${name},${name}>>`

function generate (spec, L) {
  const resolve = (ref) => ref.replace(/^#\//, '').split('/').reduce((n, k) => n[k], spec)
  const deref = (node) => (node && node.$ref ? resolve(node.$ref) : node)

  // Short type: "string", "<<schema-Device,Device>>", "array of integer"…
  function typeOf (s) {
    if (!s) return ''
    if (s.$ref) return schemaLink(refName(s.$ref))
    if (s.allOf) return s.allOf.map(typeOf).join(` ${L.and} `)
    if (s.type === 'array') return `${L.arrayOf} ${typeOf(s.items)}`
    if (s.format === 'binary') return L.file
    return s.type || 'object'
  }

  // Constraints and description of one field.
  function details (s) {
    const own = s.$ref ? {} : s
    const target = deref(s) || {}
    const parts = []
    if (own.description || (!s.$ref && target.description)) parts.push((own.description || target.description).trim())
    if (own.enum) parts.push(`${L.oneOf} ${own.enum.map((v) => '`' + v + '`').join(', ')}.`)
    const range = []
    if (own.minLength !== undefined) range.push(`≥ ${own.minLength}`)
    if (own.maxLength !== undefined) range.push(`≤ ${own.maxLength}`)
    if (own.minimum !== undefined) range.push(`≥ ${own.minimum}`)
    if (own.maximum !== undefined) range.push(`≤ ${own.maximum}`)
    if (range.length) parts.push(`(${range.join(', ')})`)
    if (own.pattern) parts.push(literal(own.pattern))
    if (own.default !== undefined) parts.push(`${L.defaultValue}: \`${own.default}\``)
    if (own.examples) parts.push(`(${L.example.toLowerCase()}${L.colon} \`${own.examples[0]}\`)`)
    return parts.join(' ')
  }

  // Table of the properties of an object schema (followed through allOf).
  function propertiesTable (s) {
    const props = []
    const collect = (node) => {
      node = deref(node)
      if (!node) return
      if (node.allOf) return node.allOf.forEach(collect)
      for (const [name, p] of Object.entries(node.properties || {})) {
        props.push([name, p, (node.required || []).includes(name)])
      }
    }
    collect(s)
    if (!props.length) return ''
    const rows = props.map(([name, p, req]) =>
      `| \`${name}\`${req ? ` (${L.required})` : ''} | ${cell(typeOf(p))} | ${cell(details(p))}`)
    return ['[cols="2,2,5",options="header"]', '|===', `| ${L.field} | ${L.type} | ${L.details}`, '', ...rows, '|==='].join('\n')
  }

  // A body or a response content: a link to a named type, or the fields inline.
  function describeContent (content) {
    const out = []
    for (const [mime, media] of Object.entries(content || {})) {
      const s = media.schema || {}
      out.push(`${L.content}${L.colon} \`${mime}\`, ${typeOf(s)}.`)
      if (!s.$ref && (s.properties || (s.allOf || []).some((x) => !x.$ref))) {
        out.push('', propertiesTable(s))
      }
      if (media.example !== undefined) {
        out.push('', `.${L.example}`, '[source,json]', '----', JSON.stringify(media.example, null, 2), '----')
      }
    }
    return out.join('\n')
  }

  const ops = []
  for (const [route, item] of Object.entries(spec.paths)) {
    for (const method of METHODS) {
      if (item[method]) ops.push({ route, method, op: item[method] })
    }
  }

  const out = []
  out.push(`= ${L.title}`, `:description: ${L.description}`, '')
  out.push(L.intro.replace('{file}', 'xref:attachment$openapi.yaml[openapi.yaml]').replace('{version}', spec.openapi), '')
  out.push(`TIP: ${L.note}`, '')
  if (spec.info.description) out.push(spec.info.description.trim(), '')

  out.push(`== ${L.summary}`, '', '[cols="1,3,5",options="header"]', '|===', `| ${L.method} | ${L.route} | ${L.purpose}`, '')
  for (const { route, method, op } of ops) {
    out.push(`| ${method.toUpperCase()} | <<op-${op.operationId},\`${route}\`>> | ${cell(op.summary)}`)
  }
  out.push('|===', '')

  for (const tag of spec.tags) {
    const tagged = ops.filter(({ op }) => (op.tags || []).includes(tag.name))
    if (!tagged.length) continue
    out.push(`== ${tag.name}`, '')
    if (tag.description) out.push(tag.description.trim(), '')
    for (const { route, method, op } of tagged) {
      out.push(`[#op-${op.operationId}]`, `=== ${method.toUpperCase()} \`${route}\``, '', `*${op.summary}*`, '')
      if (op.description) out.push(op.description.trim(), '')
      const headers = (op.parameters || []).map(deref).filter((p) => p.in === 'header' && p.required)
      for (const h of headers) out.push(`${L.header}${L.colon} \`${h.name}\`. ${h.description || ''}`.trim(), '')
      if (op.requestBody) {
        out.push(`.${L.body}`, '****')
        if (op.requestBody.description) out.push(op.requestBody.description.trim(), '')
        out.push(describeContent(op.requestBody.content), '****', '')
      }
      // One entry per status code; its content (fields, example) is attached in an open block.
      out.push(`.${L.responses}`)
      for (const [code, r0] of Object.entries(op.responses)) {
        const r = deref(r0)
        out.push(`\`${code}\`::`, r.description.trim())
        const body = describeContent(r.content)
        if (body) out.push('+', '--', body, '--')
      }
      out.push('')
    }
  }

  out.push(`[#schemas]`, `== ${L.schemas}`, '')
  for (const [name, s] of Object.entries(spec.components.schemas)) {
    out.push(`[#schema-${name}]`, `=== ${name}`, '')
    if (s.properties || s.allOf) {
      if (s.description) out.push(s.description.trim(), '')
      out.push(propertiesTable(s), '')
    } else {
      out.push(`${typeOf(s)}. ${details(s)}`, '')
    }
  }
  return out.join('\n')
}

module.exports.register = function ({ config }) {
  this.once('contentClassified', ({ playbook, contentCatalog }) => {
    const file = path.resolve(playbook.dir, config.spec || 'openapi.yaml')
    const raw = fs.readFileSync(file)
    const spec = yaml.load(raw.toString('utf8'))
    for (const component of contentCatalog.getComponents()) {
      for (const { version } of component.versions) {
        const labels = LABELS[version] || LABELS.en
        const src = { component: component.name, version, module: 'ROOT' }
        contentCatalog.addFile({
          contents: Buffer.from(generate(spec, labels)),
          src: { ...src, family: 'page', relative: 'api-reference.adoc' }
        })
        contentCatalog.addFile({ contents: raw, src: { ...src, family: 'attachment', relative: 'openapi.yaml' } })
      }
    }
  })
}
