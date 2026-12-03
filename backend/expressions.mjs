export const expressionTool={type:'function',name:'set_face_expression',description:'When the user asks the cube to laugh, look wondering/surprised, cry, act dizzy/have vertigo, or return to normal, animate its face. This is playful acting, not a medical state or a real emotion. Do not use for factual discussions or instructions not to perform an expression.',strict:true,
  parameters:{type:'object',properties:{expression:{type:'string',enum:['neutral','laugh','wonder','cry','dizzy']},duration_ms:{type:'integer',minimum:1000,maximum:12000,description:'Animation duration; normally 8000 ms, maximum 12000.'}},required:['expression','duration_ms'],additionalProperties:false}};
export function validateExpression(args){
  if(!args||typeof args!=='object'||Array.isArray(args)||Object.keys(args).some(k=>!['expression','duration_ms'].includes(k))||!expressionTool.parameters.properties.expression.enum.includes(args.expression)||!Number.isInteger(args.duration_ms)||args.duration_ms<1000||args.duration_ms>12000)throw Error('invalid_expression');
  return {name:args.expression,durationMs:args.duration_ms};
}
